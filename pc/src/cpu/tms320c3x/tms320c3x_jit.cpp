// Native blocks for the TMS320C3x core: call-threaded code.
//
// The interpreter spends about a third of its time getting to an instruction: reading the opcode through the bus pages, looking
// the handler up, the loop's checks (repeat block, hooks, trace), the counters. A block is a straight run of instructions from
// one address, compiled once into x86-64 code that calls each instruction's handler with the opcode as a constant:
//
//     mov  rcx, rbx / mov edx, <opcode> / call <handler>
//
// The handlers are the interpreter's own, so every instruction computes what it computed before. What the run loop does around
// an instruction is only emitted where the instruction can tell the difference (jit_class):
//   * the program counter is stored before an instruction that may reach the bus or change the flow, and at the block's end;
//   * the cycle count is brought up to date before such an instruction (one subtraction for the run of plain ones before it);
//   * after an instruction that reached the bus: has the time slice been ended (a handler that waits, a hook's skip)?
//   * after an instruction that may have written ST, IE, IF: was an interrupt taken, did a repeat mode begin?
// What is the same as in the interpreter, by construction:
//   * the number of instructions per time slice: a block only runs when the slice has room for all of it, otherwise the
//     interpreter single-steps to the slice's end;
//   * hooks: a block never contains a hooked address except as its first instruction, which the run loop checks as before;
//   * repeat blocks: a block ends at the repeat block's last instruction, and a block that would run past the current end
//     address is not used; RPTS and RPTB end a block;
//   * self-modifying code and code reloaded by the game: the block keeps the opcodes it was made from and is only run when
//     memory still holds them.
// The most frequent plain instructions and the conditional branch are not called but written out as x86 code (jit_native).
#include "tms320c3x.h"

#include <cstring>

#include <windows.h>

namespace {
constexpr size_t kCodeBytes = 48u << 20;
constexpr int kBytesPerInst = 320, kBlockOverhead = 64;

struct Emit
{
	uint8_t *p;
	void b(std::initializer_list<uint8_t> v) { for (uint8_t x : v) *p++ = x; }
	void d(uint32_t v) { std::memcpy(p, &v, 4); p += 4; }
	void q(uint64_t v) { std::memcpy(p, &v, 8); p += 8; }
};
}

// What an instruction can do besides computing, by its opcode. The opcode is bits 31..23; in the general group bits 22..21
// say where the operand comes from (0 register, 1 direct, 2 indirect, 3 immediate) and bits 20..16 name the destination.
//   kPure     registers and constants only, an ordinary destination: sees neither the program counter nor the cycle count
//   kMemory   reads or writes memory, which may be the board's I/O: the bus handlers read both and may end the time slice
//   kSpecial  names BK, SP, ST, IE, IF, IOF, RS, RE or RC: an interrupt may be taken, a repeat mode may begin or move
//   kFlow     branches, calls, returns, traps, RPTB, RPTS, IDLE, the power modes: the block ends after it
// Anything not known to be plain counts as the more careful class.
int tms320c3x_device::jit_class(uint32_t op)
{
	const uint32_t top = op >> 24, opc = op >> 23, mode = (op >> 21) & 3, dreg = (op >> 16) & 31;
	if (top >= 0x60 && top < 0x80) return kFlow;
	if (top >= 0x80) return kMemory;                               // parallel instructions: R0..R7 and two memory operands
	if (opc == 0x0C || opc == 0x21 || opc == 0x27) return kFlow;   // IDLE, LOPOWER / MAXSPEED, RPTS
	if (dreg >= 19) return kSpecial;
	const auto handler = s_tms320c3x_ops[op >> 21];
	if (handler == &tms320c3x_device::illegal || handler == &tms320c3x_device::unimplemented) return kSpecial;
	if (opc >= 0x40 && opc <= 0x50) return mode == 0 ? kPure : kMemory;                  // three operands: both sources registers
	if (top >= 0x40) return (mode == 0 || mode == 3) ? kPure : kMemory;                  // LDFcond, LDIcond
	// ABSF..FLOAT, LDE, LDF, LDI, LDM..NEGI, NOP, NORM, NOT, OR, RND, SUBB..XOR
	static const uint64_t plain = 0xFFFull | (1ull << 0x0D) | (1ull << 0x0E) | (1ull << 0x10) | (0x7Full << 0x12) | (1ull << 0x19) |
		(1ull << 0x1A) | (1ull << 0x1B) | (1ull << 0x20) | (1ull << 0x22) | (0x1FFull << 0x2D);
	if (opc < 0x36) return (((plain >> opc) & 1) && (mode == 0 || mode == 3)) ? kPure : kMemory;
	return kSpecial;
}

void tms320c3x_device::jit_flush()
{
	m_jit_flush = false;
	std::fill(m_jit_index.begin(), m_jit_index.end(), 0u);
	m_jit_blocks.clear();
	m_jit_blocks.emplace_back();   // index 0: "not compiled yet"
	m_jit_used = 0;
	// no page counts as a code page; the write pointers the blocks use are the bus' again
	std::fill(std::begin(m_jit_codepage), std::end(m_jit_codepage), uint8_t(0));
	m_jit_wpage.assign(std::begin(m_bus->wpage), std::end(m_bus->wpage));
}

// compiles the block that starts at `pc`; returns its index, or kJitNone when there is nothing to compile there
uint32_t tms320c3x_device::jit_compile(uint32_t pc, bool ahead)
{
	if (!m_jit_mem)
	{
		m_jit_mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, kCodeBytes, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		if (!m_jit_mem) { jit_enabled = false; return kJitNone; }
		m_jit_index.assign(kJitSpan, 0u);
		jit_flush();
	}
	if (m_jit_used + size_t(kJitMax) * kBytesPerInst + kBlockOverhead > kCodeBytes || m_jit_blocks.size() > 0x7ffffff0u)
	{
		if (ahead) return kJitNone;
		jit_flush();
	}

	const uint32_t *page = m_bus->rpage[pc >> PAGE_SHIFT];
	if (!page) return kJitNone;
	const uint32_t in_page = PAGE_WORDS - (pc & (PAGE_WORDS - 1));
	const bool repeat = !ahead && (m_r[kRegST].i32[0] & 0x100) != 0;   // RM: a repeat block is active
	const uint32_t repeat_end = m_r[kRegRE].i32[0];

	JitBlock blk;
	blk.pc = pc;
	blk.source = page + (pc & (PAGE_WORDS - 1));
	int n = 0, delay = -1;   // delay: the delayed branch whose three following instructions are part of the block
	for (; n < kJitMax && uint32_t(n) < in_page; n++)
	{
		const uint32_t a = pc + uint32_t(n);
		if (n > 0 && hook_filter[a & kHookMask])
		{
			bool hooked = false;
			for (uint32_t h : hook_pc) hooked |= a == h;
			if (hooked) break;
		}
		const uint32_t op = blk.source[n];
		blk.words[n] = op;
		if (jit_class(op) == kFlow)
		{
			// A delayed branch decides, runs the three instructions after it, then goes. The handler does that with the
			// interpreter; here the three become part of the block when they are plain or memory instructions (nothing that
			// could take an interrupt, which a delayed branch holds back) and no repeat block ends among them.
			const auto h = s_tms320c3x_ops[op >> 21];
			if (jit_native && (h == &tms320c3x_device::brcd_imm || h == &tms320c3x_device::brd_imm) && n + 4 <= kJitMax && uint32_t(n) + 4 <= in_page &&
			    !(repeat && repeat_end - a < 4u))
			{
				bool plain = true;
				for (int i = 1; i <= 3; i++) { const int c = jit_class(blk.source[n + i]); plain &= c == kPure || c == kMemory; }
				if (plain)
				{
					for (int i = 1; i <= 3; i++) blk.words[n + i] = blk.source[n + i];
					delay = n; n += 4; break;
				}
			}
			n++; break;
		}
		if (repeat && a == repeat_end) { n++; break; }
	}
	if (n == 0) return kJitNone;
	blk.count = uint16_t(n);

	const uint32_t pc_off = uint32_t(reinterpret_cast<uint8_t *>(&m_pc) - reinterpret_cast<uint8_t *>(this));
	const uint32_t ic_off = uint32_t(reinterpret_cast<uint8_t *>(&m_icount) - reinterpret_cast<uint8_t *>(this));
	const uint32_t st_off = uint32_t(reinterpret_cast<uint8_t *>(&m_r[kRegST].i32[0]) - reinterpret_cast<uint8_t *>(this));
	Emit e{m_jit_mem + m_jit_used};
	uint8_t *const start = e.p;
	std::vector<uint8_t *> exits;
	e.b({0x53});                         // push rbx
	e.b({0x48, 0x83, 0xEC, 0x30});       // sub rsp, 48       (the callees' 32 bytes, and [rsp + 32] for a delayed branch's decision)
	e.b({0x48, 0x89, 0xCB});             // mov rbx, rcx
	const uint8_t *const self = reinterpret_cast<const uint8_t *>(this);
	auto R = [&](uint32_t n) { return uint32_t(reinterpret_cast<const uint8_t *>(&m_r[n].i32[0]) - self); };
	auto call_handler = [&](uint32_t op, uint64_t target) {
		e.b({0x48, 0x89, 0xD9});                        // mov rcx, rbx
		e.b({0xBA}); e.d(op);                           // mov edx, op
		e.b({0x48, 0xB8}); e.q(target);                 // mov rax, handler
		e.b({0xFF, 0xD0});                              // call rax
	};
	auto load_eax = [&](uint32_t off) { e.b({0x8B, 0x83}); e.d(off); };
	auto load_edx = [&](uint32_t off) { e.b({0x8B, 0x93}); e.d(off); };
	auto store_eax = [&](uint32_t off) { e.b({0x89, 0x83}); e.d(off); };
	// ecx = ST without the flags in `clear` (a mask of the low byte)
	auto flags_begin = [&](uint8_t clear) { e.b({0x8B, 0x8B}); e.d(st_off); e.b({0x83, 0xE1, uint8_t(~clear)}); };
	// OR_NZ(eax) into ecx, then ST = ecx
	auto flags_nz_end = [&]() {
		e.b({0x8B, 0xD0, 0xC1, 0xEA, 0x1C, 0x83, 0xE2, 0x08, 0x0B, 0xCA});   // mov edx, eax / shr edx, 28 / and edx, 8 / or ecx, edx
		e.b({0x33, 0xD2, 0x85, 0xC0, 0x0F, 0x94, 0xC2, 0x8D, 0x0C, 0x91});   // xor edx, edx / test eax, eax / setz dl / lea ecx, [rcx + rdx*4]
		e.b({0x89, 0x8B}); e.d(st_off);                                      // mov [rbx + ST], ecx
	};
	// The instructions written out as x86 code: integer loads, arithmetic, logic and shifts, each the handler's macro (LDI,
	// ADDI, SUBI, CMPI, AND, OR, XOR, ANDN, NOT, TSTB, LSH) line for line, and STI. The destination is R0..R7 (which sets the
	// flags) or AR0..AR7, DP, IR0, IR1 (which does not); the other registers are kSpecial and stay with the handlers.
	// Whatever the code here does not do itself goes to the handler before anything has been changed:
	//   * ADDI and SUBI saturate in overflow mode: OVM set at run time;
	//   * a memory operand outside the pages with a host pointer (the board's I/O): the handler asks the bus.
	int nat_pending = 0; uint32_t nat_next = 0; bool nat_mem = false, nat_slots = false;   // (set by the loop below for each instruction)
	auto native = [&](uint32_t op, void (tms320c3x_device::*h)(uint32_t), uint64_t target) -> bool {
		using D = tms320c3x_device;
		enum { kLoad, kAnd, kOr, kXor, kAndn, kNot, kTstb, kAdd, kSub, kCmp, kStore, kLoadU, kMul, kStoreF, kLoadF };
		enum { fReg, fImm, fRegReg, fDir, fInd };
		static const struct { void (D::*h)(uint32_t); int what, form; } table[] = {
			{&D::ldi_reg, kLoad, fReg}, {&D::ldi_dir, kLoad, fDir}, {&D::ldi_ind, kLoad, fInd},
			{&D::ldiu_reg, kLoadU, fReg}, {&D::ldiu_dir, kLoadU, fDir}, {&D::ldiu_ind, kLoadU, fInd},
			{&D::and_reg, kAnd, fReg}, {&D::and_imm, kAnd, fImm}, {&D::and3_regreg, kAnd, fRegReg}, {&D::and_dir, kAnd, fDir}, {&D::and_ind, kAnd, fInd},
			{&D::or_reg, kOr, fReg}, {&D::or_imm, kOr, fImm}, {&D::or3_regreg, kOr, fRegReg}, {&D::or_dir, kOr, fDir}, {&D::or_ind, kOr, fInd},
			{&D::xor_reg, kXor, fReg}, {&D::xor_imm, kXor, fImm}, {&D::xor3_regreg, kXor, fRegReg}, {&D::xor_dir, kXor, fDir}, {&D::xor_ind, kXor, fInd},
			{&D::andn_reg, kAndn, fReg}, {&D::andn_imm, kAndn, fImm}, {&D::andn_dir, kAndn, fDir}, {&D::andn_ind, kAndn, fInd},
			{&D::not_reg, kNot, fReg}, {&D::not_imm, kNot, fImm}, {&D::not_dir, kNot, fDir}, {&D::not_ind, kNot, fInd},
			{&D::tstb_reg, kTstb, fReg}, {&D::tstb_imm, kTstb, fImm}, {&D::tstb3_regreg, kTstb, fRegReg}, {&D::tstb_dir, kTstb, fDir}, {&D::tstb_ind, kTstb, fInd},
			{&D::addi_reg, kAdd, fReg}, {&D::addi_imm, kAdd, fImm}, {&D::addi3_regreg, kAdd, fRegReg}, {&D::addi_dir, kAdd, fDir}, {&D::addi_ind, kAdd, fInd},
			{&D::subi_reg, kSub, fReg}, {&D::subi_imm, kSub, fImm}, {&D::subi3_regreg, kSub, fRegReg}, {&D::subi_dir, kSub, fDir}, {&D::subi_ind, kSub, fInd},
			{&D::cmpi_reg, kCmp, fReg}, {&D::cmpi_imm, kCmp, fImm}, {&D::cmpi3_regreg, kCmp, fRegReg}, {&D::cmpi_dir, kCmp, fDir}, {&D::cmpi_ind, kCmp, fInd},
			{&D::sti_dir, kStore, fDir}, {&D::sti_ind, kStore, fInd},
			{&D::mpyi_reg, kMul, fReg}, {&D::mpyi_imm, kMul, fImm}, {&D::mpyi3_regreg, kMul, fRegReg}, {&D::mpyi_dir, kMul, fDir}, {&D::mpyi_ind, kMul, fInd},
			{&D::stf_dir, kStoreF, fDir}, {&D::stf_ind, kStoreF, fInd}, {&D::ldf_reg, kLoadF, fReg}, {&D::ldf_dir, kLoadF, fDir}, {&D::ldf_ind, kLoadF, fInd},
			{&D::push, kStore, fInd}, {&D::pop, kLoad, fInd}, {&D::pushf, kStoreF, fInd}, {&D::popf, kLoadF, fInd},   // (through SP, see below)
		};
		const uint32_t dreg = (op >> 16) & 31, sreg = op & 31, s1reg = (op >> 8) & 31;
		const uint32_t simm = uint32_t(int32_t(int16_t(op))), uimm = uint16_t(op);
		const bool flags = dreg < 8;
		auto tail = [&](std::vector<uint8_t *> &slow) {
			if (slow.empty()) return;
				{
				// The handler instead. One that may reach the bus gets what the bus can see first: the cycle count up to and
				// including this instruction and the program counter; afterwards the count is put back, so that both ways
				// leave the same amount for the block to subtract later - unless the time slice was ended.
				const bool bus = nat_mem;
				e.b({0xEB, uint8_t(bus ? (nat_slots ? 44 : 57) : 20)});         // jmp over
				for (uint8_t *x : slow) { const int32_t rel = int32_t(e.p - (x + 4)); std::memcpy(x, &rel, 4); }
				if (bus)
				{
					e.b({0x83, 0xAB}); e.d(ic_off); e.b({uint8_t(nat_pending)});    // sub dword [rbx + icount], pending
					e.b({0xC7, 0x83}); e.d(pc_off); e.d(nat_next);                  // mov dword [rbx + pc], next
				}
				call_handler(op, target);
				if (bus)
				{
					if (!nat_slots)
					{
						e.b({0x83, 0xBB}); e.d(ic_off); e.b({0x00});                // cmp dword [rbx + icount], 0
						e.b({0x0F, 0x8E}); exits.push_back(e.p); e.d(0);            // jle out     (the time slice was ended)
					}
					e.b({0x83, 0x83}); e.d(ic_off); e.b({uint8_t(nat_pending)});    // add dword [rbx + icount], pending
				}
			}
		};

		// ---- floating point arithmetic: the operands are put where the handler puts them, then ADDF / SUBF / MPYF itself is
		// called (the interpreter's routine, the bit-exact C3x arithmetic) without the handler's decoding in between
		{
			enum { fnAdd, fnSub, fnMpy };
			enum { oD7, oD31, oS7, oS31, oS1, oT1, oT2 };
			enum { sNone, sImm, sDir, sInd, sInd1a, sInd1b };   // where the memory / constant operand comes from (it goes to TEMP1; sInd1b: TEMP2)
			static const struct { void (D::*h)(uint32_t); int fn, dst, a, b, src; } ftab[] = {
				{&D::addf_reg, fnAdd, oD7, oD7, oS7, sNone}, {&D::addf_imm, fnAdd, oD7, oD7, oT1, sImm}, {&D::addf_dir, fnAdd, oD7, oD7, oT1, sDir}, {&D::addf_ind, fnAdd, oD7, oD7, oT1, sInd},
				{&D::subf_reg, fnSub, oD7, oD7, oS7, sNone}, {&D::subf_imm, fnSub, oD7, oD7, oT1, sImm}, {&D::subf_dir, fnSub, oD7, oD7, oT1, sDir}, {&D::subf_ind, fnSub, oD7, oD7, oT1, sInd},
				{&D::mpyf_reg, fnMpy, oD31, oD31, oS31, sNone}, {&D::mpyf_imm, fnMpy, oD31, oD31, oT1, sImm}, {&D::mpyf_dir, fnMpy, oD31, oD31, oT1, sDir}, {&D::mpyf_ind, fnMpy, oD31, oD31, oT1, sInd},
				{&D::cmpf_reg, fnSub, oT2, oD7, oS7, sNone}, {&D::cmpf_imm, fnSub, oT2, oD7, oT1, sImm}, {&D::cmpf_dir, fnSub, oT2, oD7, oT1, sDir}, {&D::cmpf_ind, fnSub, oT2, oD7, oT1, sInd},
				{&D::subrf_reg, fnSub, oD7, oS7, oD7, sNone},
				{&D::addf3_regreg, fnAdd, oD7, oS1, oS7, sNone}, {&D::addf3_indreg, fnAdd, oD7, oT1, oS7, sInd1a}, {&D::addf3_regind, fnAdd, oD7, oS1, oT2, sInd1b},
				{&D::subf3_regreg, fnSub, oD7, oS1, oS7, sNone}, {&D::subf3_indreg, fnSub, oD7, oT1, oS7, sInd1a}, {&D::subf3_regind, fnSub, oD7, oS1, oT2, sInd1b},
				{&D::mpyf3_regreg, fnMpy, oD7, oS1, oS7, sNone}, {&D::mpyf3_indreg, fnMpy, oD7, oT1, oS7, sInd1a}, {&D::mpyf3_regind, fnMpy, oD7, oS1, oT2, sInd1b},
				{&D::cmpf3_regreg, fnSub, oT1, oS1, oS7, sNone}, {&D::cmpf3_indreg, fnSub, oT1, oT1, oS7, sInd1a}, {&D::cmpf3_regind, fnSub, oT1, oS1, oT2, sInd1b},
			};
			for (const auto &f : ftab)
			{
				if (f.h != h) continue;
				const uint32_t kTemp1 = 32, kTemp2 = 33;
				auto where = [&](int o) -> uint32_t {
					switch (o)
					{
					case oD7: return R(dreg & 7); case oD31: return R(dreg); case oS7: return R(sreg & 7); case oS31: return R(sreg);
					case oS1: return R(s1reg & 7); case oT1: return R(kTemp1); default: return R(kTemp2);
					}
				};
				// the memory operand's address: direct, or indirect through ARn with a constant (1 in the three-operand
				// instructions), IR0 or IR1, not the circular forms
				const uint32_t o = f.src == sInd1b ? op : op >> 8;
				const uint32_t fmode = (o >> 3) & 31, fareg = 8 + (o & 7), fdisp = f.src == sInd ? (op & 0xff) : 1, fhow = fmode & 7, fby = fmode >> 3;
				const bool ind = f.src == sInd || f.src == sInd1a || f.src == sInd1b;
				if (ind && fmode != 0x18 && (fby > 2 || fhow > 5)) return false;
				std::vector<uint8_t *> slow;
				const uint32_t temp = f.src == sInd1b ? R(kTemp2) : R(kTemp1);
				if (f.src == sImm)
				{
					// SHORT2FP
					const bool zero = uint16_t(op) == 0x8000;
					e.b({0xC7, 0x83}); e.d(temp); e.d(zero ? 0u : op << 20);
					e.b({0xC7, 0x83}); e.d(temp + 4); e.d(zero ? uint32_t(-128) : uint32_t(int32_t(int16_t(op)) >> 12));
				}
				else if (f.src != sNone)
				{
					if (f.src == sDir)
					{
						e.b({0x0F, 0xB6, 0x83}); e.d(R(16));                    // movzx eax, byte [rbx + DP]
						e.b({0xC1, 0xE0, 0x10});                                // shl eax, 16
						e.b({0x0D}); e.d(uimm);                                 // or eax, the address' low word
					}
					else
					{
						load_eax(R(fareg));
						if (fmode != 0x18 && fhow <= 3)
						{
							if (fby == 0) { e.b({uint8_t((fhow & 1) ? 0x2D : 0x05)}); e.d(fdisp); }              // add / sub eax, d
							else { e.b({uint8_t((fhow & 1) ? 0x2B : 0x03), 0x83}); e.d(R(fby == 1 ? 17 : 18)); }   // add / sub eax, [rbx + IRn]
							if (fhow >= 2) e.b({0x44, 0x8B, 0xC8});             // mov r9d, eax
						}
						e.b({0x25}); e.d(0xffffff);                             // and eax, 0xffffff
					}
					e.b({0x8B, 0xD0, 0xC1, 0xEA, uint8_t(PAGE_SHIFT)});         // mov edx, eax / shr edx, 12
					e.b({0x49, 0xBA}); e.q(uint64_t(reinterpret_cast<uintptr_t>(&m_bus->rpage[0])));   // mov r10, the page table
					e.b({0x4D, 0x8B, 0x04, 0xD2});                              // mov r8, [r10 + rdx*8]
					e.b({0x4D, 0x85, 0xC0});                                    // test r8, r8
					e.b({0x0F, 0x84}); slow.push_back(e.p); e.d(0);             // jz slow
					if (ind && fmode != 0x18 && fhow >= 2)
					{
						if (fhow <= 3) { e.b({0x44, 0x89, 0x8B}); e.d(R(fareg)); }   // mov [rbx + ARn], r9d
						else if (fby == 0) { e.b({0x81, uint8_t(fhow == 4 ? 0x83 : 0xAB)}); e.d(R(fareg)); e.d(fdisp); }   // add / sub dword [rbx + ARn], d
						else
						{
							load_edx(R(fby == 1 ? 17 : 18));
							e.b({uint8_t(fhow == 4 ? 0x01 : 0x29), 0x93}); e.d(R(fareg));   // add / sub [rbx + ARn], edx
						}
					}
					e.b({0x25}); e.d(PAGE_WORDS - 1);                           // and eax, 0xfff
					e.b({0x41, 0x8B, 0x14, 0x80});                              // mov edx, [r8 + rax*4]
					// LONG2FP
					e.b({0x8B, 0xC2, 0xC1, 0xE0, 0x08}); store_eax(temp);       // mov eax, edx / shl eax, 8 / mov [mantissa], eax
					e.b({0xC1, 0xFA, 0x18, 0x89, 0x93}); e.d(temp + 4);         // sar edx, 24 / mov [exponent], edx
				}
				void (D::*fn)(tmsreg &, tmsreg &, tmsreg &) = f.fn == fnAdd ? &D::addf : f.fn == fnSub ? &D::subf : &D::mpyf;
				uint64_t fnaddr;
				static_assert(sizeof(fn) == sizeof(fnaddr), "member function pointers are plain addresses in this build");
				std::memcpy(&fnaddr, &fn, sizeof(fnaddr));
				e.b({0x48, 0x89, 0xD9});                                        // mov rcx, rbx
				e.b({0x48, 0x8D, 0x93}); e.d(where(f.dst));                     // lea rdx, [rbx + destination]
				e.b({0x4C, 0x8D, 0x83}); e.d(where(f.a));                       // lea r8, [rbx + first operand]
				e.b({0x4C, 0x8D, 0x8B}); e.d(where(f.b));                       // lea r9, [rbx + second operand]
				e.b({0x48, 0xB8}); e.q(fnaddr);                                 // mov rax, the routine
				e.b({0xFF, 0xD0});                                              // call rax
				tail(slow);
				return true;
			}
		}
		if (h == &D::nop_reg) return true;
		if (h == &D::ldiu_imm) { e.b({0xC7, 0x83}); e.d(R(dreg)); e.d(simm); return true; }
		if (h == &D::ldi_imm)
		{
			e.b({0xC7, 0x83}); e.d(R(dreg)); e.d(simm);                     // mov dword [rbx + dreg], value
			if (flags)
			{
				const uint8_t nz = uint8_t(((simm >> 28) & 8) | ((simm == 0) << 2));
				e.b({0x83, 0xA3}); e.d(st_off); e.b({0xE1});                // and dword [rbx + ST], ~(N|Z|V|UF)
				if (nz) { e.b({0x83, 0x8B}); e.d(st_off); e.b({nz}); }      // or dword [rbx + ST], nz
			}
			return true;
		}
		// LDIcond with a register or a constant: the load happens when the condition holds; no flags
		if ((op >> 24) >= 0x50 && (op >> 24) < 0x60 && (((op >> 21) & 3) == 0 || ((op >> 21) & 3) == 3))
		{
			const bool imm = ((op >> 21) & 3) == 3;
			e.b({0x0F, 0xB6, 0x83}); e.d(st_off);       // movzx eax, byte [rbx + ST]
			e.b({0x83, 0xE0, 0x7F});                    // and eax, 0x7f
			e.b({0x48, 0xBA}); e.q(uint64_t(reinterpret_cast<uintptr_t>(jit_conditions())));   // mov rdx, table
			e.b({0x8B, 0x04, 0x82});                    // mov eax, [rdx + rax*4]
			e.b({0xA9}); e.d(1u << ((op >> 23) & 31));  // test eax, 1 << condition
			e.b({0x74, uint8_t(imm ? 10 : 12)});        // jz over
			if (imm) { e.b({0xC7, 0x83}); e.d(R(dreg)); e.d(simm); }
			else { load_edx(R(sreg)); e.b({0x89, 0x93}); e.d(R(dreg)); }
			return true;
		}
		if (h == &D::lsh_imm || h == &D::ash_imm)
		{
			const bool arith = h == &D::ash_imm;
			const int32_t count = int32_t(op << 25) >> 25;   // 7 bits, signed
			load_eax(R(dreg));
			if (flags) e.b({0x44, 0x8B, 0xC0});                             // mov r8d, eax
			if (count < -31 && arith) e.b({0xC1, 0xF8, 0x1F});              // sar eax, 31
			else if (count < -31 || count > 31) e.b({0x33, 0xC0});          // xor eax, eax
			else if (count < 0) e.b({0xC1, uint8_t(arith ? 0xF8 : 0xE8), uint8_t(-count)});   // sar / shr eax, -count
			else if (count > 0) e.b({0xC1, 0xE0, uint8_t(count)});          // shl eax, count
			store_eax(R(dreg));
			if (flags)
			{
				flags_begin(0x1F);
				if (count < 0 && count >= -32)
				{
					if (-count - 1 > 0) e.b({0x41, 0xC1, 0xE8, uint8_t(-count - 1)});   // shr r8d, -count - 1
					e.b({0x41, 0x83, 0xE0, 0x01, 0x41, 0x0B, 0xC8});                    // and r8d, 1 / or ecx, r8d
				}
				else if (count < -32 && arith) e.b({0x41, 0xC1, 0xE8, 0x1F, 0x41, 0x0B, 0xC8});   // shr r8d, 31 / or ecx, r8d   (the sign)
				else if (count > 0 && count <= 32)
				{
					if (count - 1 > 0) e.b({0x41, 0xC1, 0xE0, uint8_t(count - 1)});     // shl r8d, count - 1
					e.b({0x41, 0xC1, 0xE8, 0x1F, 0x41, 0x0B, 0xC8});                    // shr r8d, 31 / or ecx, r8d
				}
				flags_nz_end();
			}
			return true;
		}
		int what = -1, form = 0;
		for (const auto &t : table) if (t.h == h) { what = t.what; form = t.form; break; }
		if (what < 0) return false;

		// the memory operand's address. Indirect: *+ARn(d), *-ARn(d), *++ARn(d), *--ARn(d), *ARn++(d), *ARn--(d) with a constant,
		// IR0 or IR1 as d, and *ARn; the circular and bit-reversed forms stay with the handlers.
		// PUSH, PUSHF, POP, POPF are *++SP(1) and *SP--(1).
		uint32_t mode = (op >> 11) & 31, areg = 8 + ((op >> 8) & 7), disp = op & 0xff;
		if (h == &D::push || h == &D::pushf) { mode = 2; areg = 20; disp = 1; }
		if (h == &D::pop || h == &D::popf) { mode = 5; areg = 20; disp = 1; }
		const uint32_t how = mode & 7, by = mode >> 3;
		const uint32_t freg = (op >> 16) & 7;   // the floating point instructions' register
		const bool changes_ar = form == fInd && mode != 0x18 && how >= 2;
		if (form == fInd && mode != 0x18 && (by > 2 || how > 5)) return false;
		if (what == kStore && changes_ar && dreg == areg) return false;   // (which value is stored is the compiler's choice there)
		std::vector<uint8_t *> slow;
		if (what == kAdd || what == kSub || what == kMul)
		{
			e.b({0xF6, 0x83}); e.d(st_off); e.b({0x80});                    // test byte [rbx + ST], OVM
			e.b({0x0F, 0x85}); slow.push_back(e.p); e.d(0);                 // jnz slow
		}
		if (form == fDir || form == fInd)
		{
			if (form == fDir)
			{
				e.b({0x0F, 0xB6, 0x83}); e.d(R(16));                        // movzx eax, byte [rbx + DP]
				e.b({0xC1, 0xE0, 0x10});                                    // shl eax, 16
				e.b({0x0D}); e.d(uimm);                                     // or eax, the address' low word
			}
			else
			{
				load_eax(R(areg));
				if (mode != 0x18 && how <= 3)
				{
					if (by == 0) { e.b({uint8_t((how & 1) ? 0x2D : 0x05)}); e.d(disp); }             // add / sub eax, d
					else { e.b({uint8_t((how & 1) ? 0x2B : 0x03), 0x83}); e.d(R(by == 1 ? 17 : 18)); }   // add / sub eax, [rbx + IRn]
					if (how >= 2) e.b({0x44, 0x8B, 0xC8});                  // mov r9d, eax      (the register's new value)
				}
				e.b({0x25}); e.d(0xffffff);                                 // and eax, 0xffffff
			}
			// the page's host pointer; none: the handler
			// (stores go through the blocks' own table: a page with code in it has no pointer there, so the handler writes
			// and the write is noticed, see WMEM)
			const uintptr_t pages = (what == kStore || what == kStoreF) ? reinterpret_cast<uintptr_t>(m_jit_wpage.data()) : reinterpret_cast<uintptr_t>(&m_bus->rpage[0]);
			e.b({0x8B, 0xD0, 0xC1, 0xEA, uint8_t(PAGE_SHIFT)});             // mov edx, eax / shr edx, 12
			e.b({0x49, 0xBA}); e.q(uint64_t(pages));                        // mov r10, the page table
			e.b({0x4D, 0x8B, 0x04, 0xD2});                                  // mov r8, [r10 + rdx*8]
			e.b({0x4D, 0x85, 0xC0});                                        // test r8, r8
			e.b({0x0F, 0x84}); slow.push_back(e.p); e.d(0);                 // jz slow
			if (changes_ar)
			{
				if (how <= 3) { e.b({0x44, 0x89, 0x8B}); e.d(R(areg)); }    // mov [rbx + ARn], r9d
				else if (by == 0) { e.b({0x81, uint8_t(how == 4 ? 0x83 : 0xAB)}); e.d(R(areg)); e.d(disp); }   // add / sub dword [rbx + ARn], d
				else
				{
					load_edx(R(by == 1 ? 17 : 18));
					e.b({uint8_t(how == 4 ? 0x01 : 0x29), 0x93}); e.d(R(areg));                               // add / sub [rbx + ARn], edx
				}
			}
			e.b({0x25}); e.d(PAGE_WORDS - 1);                               // and eax, 0xfff
			if (what == kStore)
			{
				load_edx(R(dreg));
				e.b({0x41, 0x89, 0x14, 0x80});                              // mov [r8 + rax*4], edx
			}
			else if (what == kStoreF)
			{
				// FP2LONG: the exponent's low byte on top of the mantissa's upper 24 bits
				e.b({0x8B, 0x93}); e.d(R(freg) + 4); e.b({0xC1, 0xE2, 0x18});   // mov edx, [exponent] / shl edx, 24
				e.b({0x8B, 0x8B}); e.d(R(freg)); e.b({0xC1, 0xE9, 0x08});       // mov ecx, [mantissa] / shr ecx, 8
				e.b({0x0B, 0xD1});                                              // or edx, ecx
				e.b({0x41, 0x89, 0x14, 0x80});                                  // mov [r8 + rax*4], edx
			}
			else e.b({0x41, 0x8B, 0x14, 0x80});                             // mov edx, [r8 + rax*4]
		}
		else if (form == fImm) { e.b({0xBA}); e.d(what >= kAdd ? simm : uimm); }   // mov edx, constant
		else load_edx(R(sreg));

		const uint32_t first = R(form == fRegReg ? s1reg : dreg);   // the other operand
		switch (what)
		{
		case kLoadU: e.b({0x89, 0x93}); e.d(R(dreg)); break;                // mov [rbx + dreg], edx
		case kLoad: e.b({0x8B, 0xC2}); break;                               // mov eax, edx
		case kNot: e.b({0x8B, 0xC2, 0xF7, 0xD0}); break;                    // mov eax, edx / not eax
		case kAnd: case kTstb: load_eax(first); e.b({0x23, 0xC2}); break;   // and eax, edx
		case kOr: load_eax(first); e.b({0x0B, 0xC2}); break;                // or eax, edx
		case kXor: load_eax(first); e.b({0x33, 0xC2}); break;               // xor eax, edx
		case kAndn: load_eax(first); e.b({0xF7, 0xD2, 0x23, 0xC2}); break;  // not edx / and eax, edx
		case kAdd: load_eax(first); e.b({0x03, 0xC2}); break;               // add eax, edx
		case kSub: case kCmp: load_eax(first); e.b({0x2B, 0xC2}); break;    // sub eax, edx
		case kMul:
			// MPYI: the 24-bit operands' 64-bit product; the register gets its low word, V and LV when it does not fit
			load_eax(first);
			e.b({0xC1, 0xE0, 0x08, 0xC1, 0xF8, 0x08, 0x48, 0x63, 0xC0});    // shl eax, 8 / sar eax, 8 / movsxd rax, eax
			e.b({0xC1, 0xE2, 0x08, 0xC1, 0xFA, 0x08, 0x48, 0x63, 0xD2});    // shl edx, 8 / sar edx, 8 / movsxd rdx, edx
			e.b({0x48, 0x0F, 0xAF, 0xC2});                                  // imul rax, rdx
			store_eax(R(dreg));
			if (flags)
			{
				e.b({0x48, 0x63, 0xC8, 0x48, 0x3B, 0xC8, 0x41, 0x0F, 0x95, 0xC1});   // movsxd rcx, eax / cmp rcx, rax / setne r9b
				flags_begin(0x1E);
				e.b({0x45, 0x0F, 0xB6, 0xC9, 0x45, 0x6B, 0xC9, 0x22, 0x41, 0x0B, 0xC9});   // movzx r9d, r9b / imul r9d, r9d, V|LV / or ecx, r9d
				flags_nz_end();
			}
			break;
		case kLoadF:
			// LONG2FP (from memory) or a register copy, then N from the mantissa's sign and Z from the exponent -128
			if (form == fReg) { load_eax(R(sreg & 7)); e.b({0x8B, 0x93}); e.d(R(sreg & 7) + 4); }   // mov eax, [mantissa] / mov edx, [exponent]
			else e.b({0x8B, 0xC2, 0xC1, 0xE0, 0x08, 0xC1, 0xFA, 0x18});     // mov eax, edx / shl eax, 8 / sar edx, 24
			store_eax(R(freg));
			e.b({0x89, 0x93}); e.d(R(freg) + 4);                            // mov [exponent], edx
			flags_begin(0x1E);
			e.b({0x44, 0x8B, 0xC0, 0x41, 0xC1, 0xE8, 0x1C, 0x41, 0x83, 0xE0, 0x08, 0x41, 0x0B, 0xC8});   // mov r8d, eax / shr r8d, 28 / and r8d, 8 / or ecx, r8d
			e.b({0x83, 0xFA, 0x80, 0x41, 0x0F, 0x94, 0xC0, 0x45, 0x0F, 0xB6, 0xC0});                     // cmp edx, -128 / sete r8b / movzx r8d, r8b
			e.b({0x41, 0xC1, 0xE0, 0x02, 0x41, 0x0B, 0xC8});                                             // shl r8d, 2 / or ecx, r8d
			e.b({0x89, 0x8B}); e.d(st_off);                                                              // mov [rbx + ST], ecx
			break;
		}
		if (what <= kTstb)
		{
			if (what != kTstb) store_eax(R(dreg));
			if (flags || what == kTstb) { flags_begin(0x1E); flags_nz_end(); }
		}
		else if (what <= kCmp)
		{
			const bool f = flags || what == kCmp;
			if (f) e.b({0x41, 0x0F, 0x92, 0xC0, 0x41, 0x0F, 0x90, 0xC1});   // setc r8b / seto r9b   (carry or borrow; signed overflow)
			if (what != kCmp) store_eax(R(dreg));
			if (f)
			{
				flags_begin(0x1F);
				e.b({0x45, 0x0F, 0xB6, 0xC0, 0x41, 0x0B, 0xC8});            // movzx r8d, r8b / or ecx, r8d              (C)
				e.b({0x45, 0x0F, 0xB6, 0xC9, 0x45, 0x6B, 0xC9, 0x22, 0x41, 0x0B, 0xC9});   // movzx r9d, r9b / imul r9d, r9d, V|LV / or ecx, r9d
				flags_nz_end();
			}
		}
		tail(slow);
		return true;
	};
	int pending = 0;       // cycles of instructions that cannot see the cycle count, not yet subtracted
	bool pc_stored = false;
	for (int k = 0; k < n; k++)
	{
		const uint32_t op = blk.words[k], next = pc + uint32_t(k) + 1;
		const int cls = jit_class(op);
		void (tms320c3x_device::*handler)(uint32_t) = s_tms320c3x_ops[op >> 21];
		static_assert(sizeof(handler) == sizeof(uint64_t), "member function pointers are plain addresses in this build");
		uint64_t target;
		std::memcpy(&target, &handler, sizeof(target));
		pending++;
		if (k == delay)
		{
			if (handler == &tms320c3x_device::brcd_imm)
			{
				e.b({0x0F, 0xB6, 0x83}); e.d(st_off);       // movzx eax, byte [rbx + ST]
				e.b({0x83, 0xE0, 0x7F});                    // and eax, 0x7f
				e.b({0x48, 0xBA}); e.q(uint64_t(reinterpret_cast<uintptr_t>(jit_conditions())));   // mov rdx, table
				e.b({0x8B, 0x04, 0x82});                    // mov eax, [rdx + rax*4]
				e.b({0xA9}); e.d(1u << ((op >> 16) & 31));  // test eax, 1 << condition
				e.b({0x0F, 0x95, 0x44, 0x24, 0x20});        // setnz byte [rsp + 32]
			}
			pc_stored = false;
			continue;
		}
		// a memory instruction written out here keeps its books itself, and only on the way that reaches the bus
		nat_pending = pending; nat_next = next; nat_mem = cls == kMemory; nat_slots = delay >= 0 && k > delay;
		if (cls == kMemory && jit_native && native(op, handler, target)) { pc_stored = false; continue; }
		pc_stored = cls != kPure;
		if (cls != kPure)
		{
			e.b({0x83, 0xAB}); e.d(ic_off); e.b({uint8_t(pending)});   // sub dword [rbx + icount], pending
			pending = 0;
			e.b({0xC7, 0x83}); e.d(pc_off); e.d(next);                 // mov dword [rbx + pc], next
		}
		if (handler == &tms320c3x_device::brc_imm)
		{
			// the conditional branch: the condition table's word for the flags, the condition's bit in it; taken costs 3 cycles more
			const uint32_t cond = (op >> 16) & 31;
			e.b({0x0F, 0xB6, 0x83}); e.d(st_off);       // movzx eax, byte [rbx + ST]
			e.b({0x83, 0xE0, 0x7F});                    // and eax, 0x7f
			e.b({0x48, 0xBA}); e.q(uint64_t(reinterpret_cast<uintptr_t>(jit_conditions())));   // mov rdx, table
			e.b({0x8B, 0x04, 0x82});                    // mov eax, [rdx + rax*4]
			e.b({0xA9}); e.d(1u << cond);               // test eax, 1 << condition
			e.b({0x74, 17});                            // jz over
			e.b({0xC7, 0x83}); e.d(pc_off); e.d(next + uint32_t(int32_t(int16_t(op))));   // mov dword [rbx + pc], target
			e.b({0x83, 0xAB}); e.d(ic_off); e.b({0x03});                                  // sub dword [rbx + icount], 3
		}
		else if (!jit_native || cls != kPure || !native(op, handler, target)) { call_handler(op, target); blk.calls++; }
		if (cls == kPure || k + 1 == n || delay >= 0 && k > delay) continue;   // (nothing interrupts a delayed branch's three)
		if (cls == kSpecial)
		{
			e.b({0x81, 0xBB}); e.d(pc_off); e.d(next);         // cmp dword [rbx + pc], next
			e.b({0x0F, 0x85}); exits.push_back(e.p); e.d(0);   // jne out     (an interrupt was taken)
			e.b({0xF6, 0x83}); e.d(st_off + 1); e.b({0x01});   // test byte [rbx + ST + 1], 1      (RM is bit 8)
			e.b({0x0F, 0x85}); exits.push_back(e.p); e.d(0);   // jnz out     (repeat mode: the run loop's test decides)
		}
		e.b({0x83, 0xBB}); e.d(ic_off); e.b({0x00});           // cmp dword [rbx + icount], 0
		e.b({0x0F, 0x8E}); exits.push_back(e.p); e.d(0);       // jle out     (the time slice was ended)
	}
	if (pending) { e.b({0x83, 0xAB}); e.d(ic_off); e.b({uint8_t(pending)}); }       // sub dword [rbx + icount], pending
	if (delay >= 0)
	{
		const uint32_t op = blk.words[delay], after = pc + uint32_t(n);
		if (s_tms320c3x_ops[op >> 21] == &tms320c3x_device::brd_imm) { e.b({0xC7, 0x83}); e.d(pc_off); e.d(op & 0xffffff); }
		else
		{
			e.b({0xB8}); e.d(after);                                    // mov eax, the address after the three
			e.b({0xBA}); e.d(after - 1 + uint32_t(int32_t(int16_t(op))));   // mov edx, the branch's target (counted from its third word on)
			e.b({0x80, 0x7C, 0x24, 0x20, 0x00});                        // cmp byte [rsp + 32], 0
			e.b({0x0F, 0x45, 0xC2});                                    // cmovne eax, edx
			e.b({0x89, 0x83}); e.d(pc_off);                             // mov [rbx + pc], eax
		}
	}
	else if (!pc_stored) { e.b({0xC7, 0x83}); e.d(pc_off); e.d(pc + uint32_t(n)); }  // mov dword [rbx + pc], the block's end
	for (uint8_t *x : exits) { const int32_t rel = int32_t(e.p - (x + 4)); std::memcpy(x, &rel, 4); }
	e.b({0x48, 0x83, 0xC4, 0x30});       // add rsp, 48
	e.b({0x5B});                         // pop rbx
	e.b({0xC3});                         // ret
	m_jit_used += size_t(e.p - start);
	FlushInstructionCache(GetCurrentProcess(), start, size_t(e.p - start));
	blk.code = reinterpret_cast<void (*)(tms320c3x_device *)>(start);
	m_jit_blocks.push_back(blk);
	return uint32_t(m_jit_blocks.size() - 1);
}

// The program translated before it runs.
//
// When the game's program is in memory (the machine has found its hooks, which is when refresh_hooks() is called), every
// place a block can start at is looked for and compiled at once: the word after each instruction that ends a block and the
// target of each branch and call with a fixed address, over the whole code area. Words that are data give a few blocks that
// never run. What cannot be found this way (jumps through registers and tables into the middle of such a run) is compiled
// when it is first reached, as before; code the game loads later is recognised by the comparison at a block's entry.
// Blocks are made without a repeat block in mind: where one ends inside a block, the run loop compiles it again.
void tms320c3x_device::jit_precompile()
{
	jit_ahead = 0;
	if (!m_jit_mem && jit_compile(m_pc, true) == kJitNone && !m_jit_mem) return;   // (allocates)
	std::vector<uint8_t> leader(kJitSpan, 0);
	std::vector<uint32_t> work;
	auto add = [&](uint32_t a) { if (a < kJitSpan && !leader[a] && m_bus->rpage[a >> PAGE_SHIFT]) { leader[a] = 1; work.push_back(a); } };
	for (uint32_t a = 0; a < kJitSpan; a++)
	{
		const uint32_t *page = m_bus->rpage[a >> PAGE_SHIFT];
		if (!page) { a |= PAGE_WORDS - 1; continue; }
		const uint32_t op = page[a & (PAGE_WORDS - 1)];
		if (a < 0x40) { add(op); continue; }   // the reset and interrupt vectors
		if (jit_class(op) != kFlow) continue;
		const auto h = s_tms320c3x_ops[op >> 21];
		const uint32_t rel = uint32_t(int32_t(int16_t(op)));
		add(a + 1); add(a + 4);
		if (h == &tms320c3x_device::brc_imm || h == &tms320c3x_device::dbc_imm) add(a + 1 + rel);
		else if (h == &tms320c3x_device::brcd_imm || h == &tms320c3x_device::dbcd_imm) add(a + 3 + rel);
		else if (h == &tms320c3x_device::br_imm || h == &tms320c3x_device::brd_imm || h == &tms320c3x_device::call_imm) add(op & 0xffffff);
		else if (h == &tms320c3x_device::callc_imm) add(a + 1 + rel);
	}
	for (uint32_t h : hook_pc) if (h != ~0u) add(h);
	while (!work.empty())
	{
		const uint32_t a = work.back(); work.pop_back();
		if (m_jit_index[a] != 0) continue;
		const uint32_t bi = jit_compile(a, true);
		if (bi == kJitNone) { if (m_jit_used + size_t(kJitMax) * kBytesPerInst + kBlockOverhead > kCodeBytes) break; continue; }
		m_jit_index[a] = bi;
		jit_ahead++;
		add(a + m_jit_blocks[bi].count);   // where a block was cut (its length, a hook) the next one begins
	}
}
