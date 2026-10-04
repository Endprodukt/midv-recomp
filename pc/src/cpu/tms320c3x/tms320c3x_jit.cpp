// Native blocks for the TMS320C3x core: stage 1, call-threaded code.
//
// The interpreter spends about a third of its time getting to an instruction: reading the opcode through the bus pages, looking
// the handler up, the loop's checks (repeat block, hooks, trace), the counters. A block is a straight run of instructions from
// one address, compiled once into x86-64 code that does, per instruction, exactly what the loop does - program counter, cycle
// count, the instruction's handler with the opcode as a constant - without the fetch, the lookup and the checks:
//
//     mov  dword [rbx + pc], <address + 1>
//     dec  dword [rbx + icount]
//     mov  rcx, rbx / mov edx, <opcode> / call <handler>
//     cmp  dword [rbx + pc], <address + 1> / jne out      ; the instruction changed the flow (branch, trap, interrupt)
//     cmp  dword [rbx + icount], 0        / jle out      ; the time slice was ended (IDLE, a handler that waits)
//
// The handlers are the interpreter's own, so every instruction computes what it computed before. What is the same as in the
// interpreter, by construction:
//   * the number of instructions per time slice: a block only runs when the slice has room for all of it, otherwise the
//     interpreter single-steps to the slice's end;
//   * hooks: a block never contains a hooked address except as its first instruction, which the run loop checks as before;
//   * repeat blocks: a block ends at the repeat block's last instruction, and a block that would run past the current end
//     address is not used;
//   * self-modifying code and code reloaded by the game: the block keeps the opcodes it was made from and is only run when
//     memory still holds them.
// Stage 2 (not here) replaces the calls of the most frequent handlers by code of their own.
#include "tms320c3x.h"

#include <cstring>

#include <windows.h>

namespace {
constexpr size_t kCodeBytes = 12u << 20;
constexpr int kBytesPerInst = 110, kBlockOverhead = 32;

struct Emit
{
	uint8_t *p;
	void b(std::initializer_list<uint8_t> v) { for (uint8_t x : v) *p++ = x; }
	void d(uint32_t v) { std::memcpy(p, &v, 4); p += 4; }
	void q(uint64_t v) { std::memcpy(p, &v, 8); p += 8; }
};
}

void tms320c3x_device::jit_flush()
{
	m_jit_flush = false;
	std::fill(m_jit_index.begin(), m_jit_index.end(), 0u);
	m_jit_blocks.clear();
	m_jit_blocks.emplace_back();   // index 0: "not compiled yet"
	m_jit_used = 0;
}

// compiles the block that starts at `pc`; returns its index, or kJitNone when there is nothing to compile there
uint32_t tms320c3x_device::jit_compile(uint32_t pc)
{
	if (!m_jit_mem)
	{
		m_jit_mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, kCodeBytes, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		if (!m_jit_mem) { jit_enabled = false; return kJitNone; }
		m_jit_index.assign(kJitSpan, 0u);
		jit_flush();
	}
	if (m_jit_used + size_t(kJitMax) * kBytesPerInst + kBlockOverhead > kCodeBytes || m_jit_blocks.size() > 0x7ffffff0u) jit_flush();

	const uint32_t *page = m_bus->rpage[pc >> PAGE_SHIFT];
	if (!page) return kJitNone;
	const uint32_t in_page = PAGE_WORDS - (pc & (PAGE_WORDS - 1));
	const bool repeat = (m_r[kRegST].i32[0] & 0x100) != 0;   // RM: a repeat block is active
	const uint32_t repeat_end = m_r[kRegRE].i32[0];

	JitBlock blk;
	blk.pc = pc;
	blk.source = page + (pc & (PAGE_WORDS - 1));
	int n = 0;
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
		if ((op >> 24) >= 0x60 && (op >> 24) < 0x80) { n++; break; }   // branches, calls, returns, traps, RPTB: the flow changes here
		if (repeat && a == repeat_end) { n++; break; }
	}
	if (n == 0) return kJitNone;
	blk.count = uint16_t(n);

	const uint32_t pc_off = uint32_t(reinterpret_cast<uint8_t *>(&m_pc) - reinterpret_cast<uint8_t *>(this));
	const uint32_t ic_off = uint32_t(reinterpret_cast<uint8_t *>(&m_icount) - reinterpret_cast<uint8_t *>(this));
	const uint32_t st_off = uint32_t(reinterpret_cast<uint8_t *>(&m_r[kRegST].i32[0]) - reinterpret_cast<uint8_t *>(this));
	const uint32_t re_off = uint32_t(reinterpret_cast<uint8_t *>(&m_r[kRegRE].i32[0]) - reinterpret_cast<uint8_t *>(this));
	Emit e{m_jit_mem + m_jit_used};
	uint8_t *const start = e.p;
	std::vector<uint8_t *> exits;
	e.b({0x53});                         // push rbx
	e.b({0x48, 0x83, 0xEC, 0x20});       // sub rsp, 32
	e.b({0x48, 0x89, 0xCB});             // mov rbx, rcx
	for (int k = 0; k < n; k++)
	{
		const uint32_t op = blk.words[k], next = pc + uint32_t(k) + 1;
		void (tms320c3x_device::*handler)(uint32_t) = s_tms320c3x_ops[op >> 21];
		static_assert(sizeof(handler) == sizeof(uint64_t), "member function pointers are plain addresses in this build");
		uint64_t target;
		std::memcpy(&target, &handler, sizeof(target));
		e.b({0xC7, 0x83}); e.d(pc_off); e.d(next);      // mov dword [rbx + pc], next
		e.b({0xFF, 0x8B}); e.d(ic_off);                 // dec dword [rbx + icount]
		e.b({0x48, 0x89, 0xD9});                        // mov rcx, rbx
		e.b({0xBA}); e.d(op);                           // mov edx, op
		e.b({0x48, 0xB8}); e.q(target);                 // mov rax, handler
		e.b({0xFF, 0xD0});                              // call rax
		if (k + 1 < n)
		{
			e.b({0x81, 0xBB}); e.d(pc_off); e.d(next);  // cmp dword [rbx + pc], next
			e.b({0x0F, 0x85}); exits.push_back(e.p); e.d(0);   // jne out
			e.b({0x83, 0xBB}); e.d(ic_off); e.b({0x00});       // cmp dword [rbx + icount], 0
			e.b({0x0F, 0x8E}); exits.push_back(e.p); e.d(0);   // jle out
			// the run loop's repeat test: with RM set, the instruction at RE is followed by the loop's decision (RPTS sets
			// both for the instruction after it, RPTB for its block, and a block may have been compiled before either)
			e.b({0xF6, 0x83}); e.d(st_off + 1); e.b({0x01});   // test byte [rbx + ST + 1], 1      (RM is bit 8)
			e.b({0x74, 0x10});                                 // jz +16
			e.b({0x81, 0xBB}); e.d(re_off); e.d(next - 1);     // cmp dword [rbx + RE], this instruction's address
			e.b({0x0F, 0x84}); exits.push_back(e.p); e.d(0);   // je out
		}
	}
	for (uint8_t *x : exits) { const int32_t rel = int32_t(e.p - (x + 4)); std::memcpy(x, &rel, 4); }
	e.b({0x48, 0x83, 0xC4, 0x20});       // add rsp, 32
	e.b({0x5B});                         // pop rbx
	e.b({0xC3});                         // ret
	m_jit_used += size_t(e.p - start);
	FlushInstructionCache(GetCurrentProcess(), start, size_t(e.p - start));
	blk.code = reinterpret_cast<void (*)(tms320c3x_device *)>(start);
	m_jit_blocks.push_back(blk);
	return uint32_t(m_jit_blocks.size() - 1);
}
