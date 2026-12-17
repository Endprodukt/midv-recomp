// A small MIPS III / IV disassembler for logs and tools (the handler names of mips3_ops.h plus the operands).
#include "mips3.h"
#include "mips3_ops.h"

#include <cstdio>

namespace mips {

static const char *const kReg[32] = {
	"zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
	"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra" };

std::string disasm(uint32_t pc, uint32_t op)
{
	char buf[128];
	const Op o = decode(op);
	std::string name = handler_name(o) + 2;
	if (!name.empty() && name.back() == '_') name.pop_back();
	const int rs = (op >> 21) & 31, rt = (op >> 16) & 31, rd = (op >> 11) & 31, sa = (op >> 6) & 31;
	const int16_t simm = int16_t(op);
	const uint32_t btarget = pc + 4 + (uint32_t(int32_t(simm)) << 2);
	if (op == 0) return "nop";
	switch (o)
	{
		case Op::j: case Op::jal: snprintf(buf, sizeof(buf), "%s %08X", name.c_str(), ((pc + 4) & 0xf0000000) | ((op & 0x3ffffff) << 2)); break;
		case Op::beq: case Op::bne: case Op::beql: case Op::bnel:
			snprintf(buf, sizeof(buf), "%s %s,%s,%08X", name.c_str(), kReg[rs], kReg[rt], btarget); break;
		case Op::blez: case Op::bgtz: case Op::blezl: case Op::bgtzl: case Op::bltz: case Op::bgez: case Op::bltzl: case Op::bgezl:
		case Op::bltzal: case Op::bgezal: case Op::bltzall: case Op::bgezall:
			snprintf(buf, sizeof(buf), "%s %s,%08X", name.c_str(), kReg[rs], btarget); break;
		case Op::bc1: snprintf(buf, sizeof(buf), "bc1%s%s cc%d,%08X", (op >> 16) & 1 ? "t" : "f", (op >> 17) & 1 ? "l" : "", (op >> 18) & 7, btarget); break;
		case Op::jr: snprintf(buf, sizeof(buf), "jr %s", kReg[rs]); break;
		case Op::jalr: snprintf(buf, sizeof(buf), "jalr %s,%s", kReg[rd], kReg[rs]); break;
		case Op::addi: case Op::addiu: case Op::slti: case Op::sltiu: case Op::daddi: case Op::daddiu:
			snprintf(buf, sizeof(buf), "%s %s,%s,%d", name.c_str(), kReg[rt], kReg[rs], simm); break;
		case Op::andi: case Op::ori: case Op::xori: snprintf(buf, sizeof(buf), "%s %s,%s,$%04X", name.c_str(), kReg[rt], kReg[rs], op & 0xffff); break;
		case Op::lui: snprintf(buf, sizeof(buf), "lui %s,$%04X", kReg[rt], op & 0xffff); break;
		case Op::lb: case Op::lh: case Op::lw: case Op::lbu: case Op::lhu: case Op::lwu: case Op::ld: case Op::sb: case Op::sh: case Op::sw:
		case Op::sd: case Op::lwl: case Op::lwr: case Op::ldl: case Op::ldr: case Op::swl: case Op::swr: case Op::sdl: case Op::sdr:
		case Op::ll: case Op::lld: case Op::sc: case Op::scd:
			snprintf(buf, sizeof(buf), "%s %s,%d(%s)", name.c_str(), kReg[rt], simm, kReg[rs]); break;
		case Op::lwc1: case Op::ldc1: case Op::swc1: case Op::sdc1:
			snprintf(buf, sizeof(buf), "%s f%d,%d(%s)", name.c_str(), rt, simm, kReg[rs]); break;
		case Op::cache: snprintf(buf, sizeof(buf), "cache $%02X,%d(%s)", rt, simm, kReg[rs]); break;
		case Op::sll: case Op::srl: case Op::sra: case Op::dsll: case Op::dsrl: case Op::dsra: case Op::dsll32: case Op::dsrl32: case Op::dsra32:
			snprintf(buf, sizeof(buf), "%s %s,%s,%d", name.c_str(), kReg[rd], kReg[rt], sa); break;
		case Op::sllv: case Op::srlv: case Op::srav: case Op::dsllv: case Op::dsrlv: case Op::dsrav:
			snprintf(buf, sizeof(buf), "%s %s,%s,%s", name.c_str(), kReg[rd], kReg[rt], kReg[rs]); break;
		case Op::mfhi: case Op::mflo: snprintf(buf, sizeof(buf), "%s %s", name.c_str(), kReg[rd]); break;
		case Op::mthi: case Op::mtlo: snprintf(buf, sizeof(buf), "%s %s", name.c_str(), kReg[rs]); break;
		case Op::mult: case Op::multu: case Op::div: case Op::divu: case Op::dmult: case Op::dmultu: case Op::ddiv: case Op::ddivu:
			snprintf(buf, sizeof(buf), "%s %s,%s", name.c_str(), kReg[rs], kReg[rt]); break;
		case Op::mfc0: case Op::dmfc0: case Op::mtc0: case Op::dmtc0: case Op::cfc0: case Op::ctc0:
			snprintf(buf, sizeof(buf), "%s %s,cp0r%d", name.c_str(), kReg[rt], rd); break;
		case Op::mfc1: case Op::dmfc1: case Op::mtc1: case Op::dmtc1: snprintf(buf, sizeof(buf), "%s %s,f%d", name.c_str(), kReg[rt], rd); break;
		case Op::cfc1: case Op::ctc1: snprintf(buf, sizeof(buf), "%s %s,fcr%d", name.c_str(), kReg[rt], rd); break;
		case Op::cop1_arith:
		{
			static const char *const fn[64] = { "add", "sub", "mul", "div", "sqrt", "abs", "mov", "neg", "round.l", "trunc.l", "ceil.l", "floor.l",
				"round.w", "trunc.w", "ceil.w", "floor.w", "?", "movcf", "movz", "movn", "?", "recip", "rsqrt", "?", "?", "?", "?", "?", "?", "?", "?", "?",
				"cvt.s", "cvt.d", "?", "?", "cvt.w", "cvt.l", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?",
				"c.f", "c.un", "c.eq", "c.ueq", "c.olt", "c.ult", "c.ole", "c.ule", "c.sf", "c.ngle", "c.seq", "c.ngl", "c.lt", "c.nge", "c.le", "c.ngt" };
			static const char fmt[32] = { '?','?','?','?','?','?','?','?','?','?','?','?','?','?','?','?','s','d','?','?','w','l','?','?','?','?','?','?','?','?','?','?' };
			if ((op & 0x30) == 0x30) snprintf(buf, sizeof(buf), "%s.%c cc%d,f%d,f%d", fn[op & 63], fmt[rs], (op >> 8) & 7, rd, rt);
			else snprintf(buf, sizeof(buf), "%s.%c f%d,f%d,f%d", fn[op & 63], fmt[rs], sa, rd, rt);
			break;
		}
		case Op::movz: case Op::movn: case Op::add: case Op::addu: case Op::sub: case Op::subu: case Op::and_: case Op::or_: case Op::xor_:
		case Op::nor: case Op::slt: case Op::sltu: case Op::dadd: case Op::daddu: case Op::dsub: case Op::dsubu:
			snprintf(buf, sizeof(buf), "%s %s,%s,%s", name.c_str(), kReg[rd], kReg[rs], kReg[rt]); break;
		default: snprintf(buf, sizeof(buf), "%s ($%08X)", name.c_str(), op); break;
	}
	return buf;
}

} // namespace mips
