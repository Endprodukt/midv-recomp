// The recompiler of the DCS sound board's program: C++ made from the user's sound ROMs, compiled into the program.
//
// The same way as the main CPU's (tms320c3x_recomp.cpp): the headless tool runs the game, the translator makes the blocks
// of the sound program as it is booted and runs (adsp2100_jit.hxx), every block is kept, and recomp_write() writes each
// as a C++ function - what jit_compile emits for it, instruction for instruction, with the core's routines called by name
// and the decoded operands as constants. The generated files include the core a second time under a name of their own,
// so the compiler builds the routines into the blocks. At run time a block of the recompiled program is used where the
// translator would make one from the same words with the same ends of DO UNTIL loops in it; everything else is translated
// as before.
#include "adsp2100.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

namespace {
AdspRecompSet *&set_head() { static AdspRecompSet *head = nullptr; return head; }

// (made again after a set is registered: a module loaded at run time adds its sets)
bool g_index_stale = true;
const std::unordered_multimap<uint32_t, const AdspRecompBlock *> &recomp_index()
{
	static std::unordered_multimap<uint32_t, const AdspRecompBlock *> index;
	if (g_index_stale)
	{
		g_index_stale = false;
		index.clear();
		for (const AdspRecompSet *s = set_head(); s; s = s->next)
			for (size_t i = 0; i < s->count; i++) index.emplace(s->blocks[i].pc, &s->blocks[i]);
	}
	return index;
}

// every address inside a recompiled block -> the block and the instruction's place in it
bool g_parts_stale = true;
const std::unordered_multimap<uint32_t, std::pair<const AdspRecompBlock *, int>> &recomp_parts_index()
{
	static std::unordered_multimap<uint32_t, std::pair<const AdspRecompBlock *, int>> index;
	if (g_parts_stale)
	{
		g_parts_stale = false;
		index.clear();
		for (const AdspRecompSet *s = set_head(); s; s = s->next)
			for (size_t i = 0; i < s->count; i++)
				for (uint32_t k = 0; k < s->blocks[i].count; k++) index.emplace(s->blocks[i].pc + k, std::make_pair(&s->blocks[i], int(k)));
	}
	return index;
}

std::string ident(const char *name)
{
	std::string r;
	for (const char *p = name; *p; p++) r += (std::isalnum(uint8_t(*p)) ? *p : '_');
	return r;
}
uint32_t hash32(const std::string &s)
{
	uint32_t h = 2166136261u;
	for (char ch : s) { h ^= uint8_t(ch); h *= 16777619u; }
	return h;
}
uint32_t bits(uint32_t x, int n, int w) { return (x >> n) & ((1u << w) - 1); }
}

void adsp_recomp_register(AdspRecompSet *set) { set->next = set_head(); set_head() = set; g_index_stale = g_parts_stale = true; }
const AdspRecompSet *adsp_recomp_sets() { return set_head(); }

bool adsp21xx_device::RecompKey::operator<(const RecompKey &o) const
{
	if (pc != o.pc) return pc < o.pc;
	if (count != o.count) return count < o.count;
	if (loopmask != o.loopmask) return loopmask < o.loopmask;
	return std::memcmp(words, o.words, count * sizeof(uint32_t)) < 0;
}

void (*adsp21xx_device::recomp_find(const JitBlock &blk))(adsp21xx_device *)
{
	if (!set_head()) return nullptr;
	const auto range = recomp_index().equal_range(blk.pc);
	for (auto it = range.first; it != range.second; ++it)
	{
		const AdspRecompBlock *b = it->second;
		if (b->count == blk.count && b->loopmask == blk.loopmask && std::memcmp(b->words, blk.words, size_t(blk.count) * sizeof(uint32_t)) == 0) return b->fn;
	}
	return nullptr;
}

// A run of a recompiled block's instructions for the block formed at blk.pc: the block that has this address in it, with
// the same words and the same ends of DO UNTIL loops from there on, for as many instructions as both have.
const AdspRecompBlock *adsp21xx_device::recomp_find_part(const JitBlock &blk, int &from, int &to)
{
	if (!set_head()) return nullptr;
	const auto range = recomp_parts_index().equal_range(blk.pc);
	for (auto it = range.first; it != range.second; ++it)
	{
		const AdspRecompBlock *b = it->second.first;
		const int k = it->second.second, m = std::min(int(blk.count), int(b->count) - k);
		const uint32_t ends = m >= 32 ? ~0u : (1u << m) - 1;
		if ((((b->loopmask >> k) ^ blk.loopmask) & ends) != 0) continue;
		if (std::memcmp(b->words + k, blk.words, size_t(m) * sizeof(uint32_t)) != 0) continue;
		from = k; to = k + m;
		return b;
	}
	return nullptr;
}

void adsp21xx_device::recomp_keep()
{
	for (size_t i = 1; i < m_jit_blocks.size(); i++)
	{
		const JitBlock &b = m_jit_blocks[i];
		if (b.count == 0) continue;
		RecompKey k{};
		k.pc = b.pc; k.count = b.count; k.loopmask = b.loopmask;
		std::memcpy(k.words, b.words, sizeof(k.words));
		m_recomp_kept.push_back(k);
	}
}

// One block as C++: what jit_compile emits for it (adsp2100_jit.hxx), statement for statement.
//
// part: the block's second function instead, `<name>_p(core, from, to)`: any run of its instructions, from one of them up
// to another (not included) - the single instruction at the end of a time slice, the rest of a block a slice ended in -
// so that those are not translated while the game runs either (recomp_find_part). The same statements; the instructions
// not counted yet are a variable there (`pend`), and after each instruction the run may end as a block ends.
static void emit_block(std::string &o, const adsp21xx_device::RecompKey &k, const char *fname, bool is2181, bool part)
{
	char line[512];
	auto put = [&](const char *fmt, auto... a) { std::snprintf(line, sizeof(line), fmt, a...); o += line; };
	const int n = int(k.count);
	int pending = 0;
	bool pc_current = false;
	// the instructions of the block that have run and are not counted yet, as the generated code names them
	auto P = [&]() { return part ? std::string("pend") : std::to_string(pending); };
	if (part)
	{
		put("static void %s_p(adsp21xx_device *core, int from, int to)\n{\n\tD *const c = reinterpret_cast<D *>(core);\n\tint pend = 0;\n\t(void)to;\n\tswitch (from)\n\t{\n", fname);
		for (int i = 0; i < n; i++) put("\tcase %d: goto L%d;\n", i, i);
		o += "\tdefault: return;\n\t}\n";
	}
	else put("static void %s(adsp21xx_device *core)\n{\n\tD *const c = reinterpret_cast<D *>(core);\n", fname);
	auto write_may_interrupt = [&](uint32_t grp, uint32_t reg) { return grp == 3 && (reg == 0x03 || reg == 0x04 || reg == 0x0c); };
	// a register's value as an expression / a register written with one
	auto read_reg = [&](uint32_t grp, uint32_t reg) -> std::string {
		char t[64];
		if (grp == 3 && reg > 7) std::snprintf(t, sizeof(t), "c->j_rd3(%u, %s)", reg, P().c_str());
		else std::snprintf(t, sizeof(t), "c->read_reg%u(%u)", grp, reg);
		return t;
	};
	auto write_reg = [&](uint32_t grp, uint32_t reg, const std::string &v) {
		if (grp == 3 && !(reg == 0x00 || reg == 0x06 || reg == 0x07 || reg == 0x0d)) put("\tc->j_wr3(%u, %s, %s);\n", reg, v.c_str(), P().c_str());
		else put("\tc->write_reg%u(%u, %s);\n", grp, reg, v.c_str());
	};
	auto cond = [&](uint32_t cc) -> std::string {
		char t[96];
		if (cc == 14) std::snprintf(t, sizeof(t), "c->j_cond14()");
		else std::snprintf(t, sizeof(t), "c->m_condition_table[(%u << 8) | c->m_astat]", cc);
		return t;
	};
	auto arith = [&](uint32_t top) { return (top & 2) ? ((top & 4) ? "alu_op_af" : "alu_op_ar") : ((top & 4) ? "mac_op_mf" : "mac_op_mr"); };
	for (int i = 0; i < n; i++)
	{
		const uint32_t op = k.words[i], a = k.pc + uint32_t(i), top = (op >> 16) & 0xff;
		const bool flow = top == 0x03 || top == 0x0a || top == 0x0b || (top >= 0x18 && top <= 0x1f) || (top == 0x02 && (op & 0x8000));
		const bool generic = (top >= 0x01 && top <= 0x09 && !(top == 0x02 && (op & 0x8000))) || top == 0x0b || top == 0x0c ||
			(is2181 && top >= 0x20 && top <= 0x2f);
		const bool irq_write = (top == 0x0d && write_may_interrupt(bits(op, 10, 2), bits(op, 4, 4))) ||
			(top >= 0x30 && top <= 0x3f && write_may_interrupt((top >> 2) & 3, bits(op, 0, 4))) ||
			(top >= 0x80 && top <= 0x8f && write_may_interrupt((top >> 2) & 3, bits(op, 0, 4)));
		const bool loop_end = (k.loopmask >> i) & 1;
		const bool data_write_op = ((top == 0x12 || top == 0x13) && (op & 0x8000)) || (top >= 0x68 && top <= 0x6f) || (top >= 0x78 && top <= 0x7f) ||
			(top >= 0x90 && top <= 0xbf);
		const bool full = generic || irq_write;
		const bool pc_matters = flow || full || loop_end || (top >= 0x14 && top <= 0x17);
		const bool may_leave = (full || loop_end) && !flow;
		if (part) put("L%d:\n", i);
		put("\t// %04X: %06X\n", a, op);
		if (part) { if (flow || full) o += "\tc->m_icount -= pend; pend = 0;\n"; }
		else if ((flow || full) && pending) { put("\tc->m_icount -= %d;\n", pending); pending = 0; }
		if (pc_matters) put("\tc->m_pc = 0x%04X;\n", a + 1);
		pc_current = pc_matters;
		if (loop_end) put("\tif (c->m_loop == 0x%04X) c->j_loop_end();\n", a);

		if (generic) put("\tc->m_ppc = 0x%04X; c->j_generic(0x%06Xu);\n", a, op);
		else if (top == 0x00) {}
		else if (top == 0x02) put("\tc->m_idle = 1; c->m_icount = 0;\n");
		else if (top == 0x0a) put("\tif (%s) c->j_ret(%u);\n", cond(bits(op, 0, 4)).c_str(), bits(op, 4, 1));
		else if (top == 0x0d)
		{
			put("\t{ const int32_t v = %s;\n", read_reg(bits(op, 8, 2), bits(op, 0, 4)).c_str());
			write_reg(bits(op, 10, 2), bits(op, 4, 4), "v");
			put("\t}\n");
		}
		else if (top == 0x0e) put("\tif (%s) c->shift_op(0x%06Xu);\n", cond(bits(op, 0, 4)).c_str(), op);
		else if (top == 0x0f) put("\tc->shift_op_imm(0x%06Xu);\n", op);
		else if (top == 0x10)
		{
			put("\tc->shift_op(0x%06Xu);\n\t{ const int32_t v = %s;\n", op, read_reg(0, bits(op, 0, 4)).c_str());
			write_reg(0, bits(op, 4, 4), "v");
			put("\t}\n");
		}
		else if (top >= 0x11 && top <= 0x13)
		{
			const char *rdf = top == 0x11 ? "j_pr2" : top == 0x12 ? "j_dr1" : "j_dr2";
			const char *wrf = top == 0x11 ? "j_pw2" : top == 0x12 ? "j_dw1" : "j_dw2";
			if (op & 0x8000) put("\tc->%s(0x%06Xu, %s, %s);\n\tc->shift_op(0x%06Xu);\n", wrf, op, read_reg(0, bits(op, 4, 4)).c_str(), P().c_str(), op);
			else
			{
				put("\tc->shift_op(0x%06Xu);\n\t{ const int32_t v = int32_t(c->%s(0x%06Xu, %s));\n", op, rdf, op, P().c_str());
				write_reg(0, bits(op, 4, 4), "v");
				put("\t}\n");
			}
		}
		else if (top >= 0x14 && top <= 0x17) put("\tc->j_do_until(0x%05Xu);\n", op & 0x3ffff);
		else if (top >= 0x18 && top <= 0x1b)
		{
			const uint32_t target = bits(op, 4, 14);
			put("\tif (%s)\n\t{\n\t\tc->m_pc = 0x%04X;\n", cond(bits(op, 0, 4)).c_str(), target);
			if (target <= a && a - target <= 6) put("\t\tc->m_ppc = 0x%04X; c->j_jump_taken(0x%06Xu);\n", a, op);
			put("\t}\n");
		}
		else if (top >= 0x1c && top <= 0x1f) put("\tif (%s) { c->j_push_pc(); c->m_pc = 0x%04X; }\n", cond(bits(op, 0, 4)).c_str(), bits(op, 4, 14));
		else if (top >= 0x20 && top <= 0x27) put("\tif (%s) c->%s(0x%06Xu);\n", cond(bits(op, 0, 4)).c_str(), arith(top), op);
		else if (top >= 0x28 && top <= 0x2f)
		{
			put("\t{ const int32_t v = %s;\n\tc->%s(0x%06Xu);\n", read_reg(0, bits(op, 0, 4)).c_str(), arith(top), op);
			write_reg(0, bits(op, 4, 4), "v");
			put("\t}\n");
		}
		else if (top >= 0x30 && top <= 0x3f)
		{
			char v[24]; std::snprintf(v, sizeof(v), "%d", util::sext(op >> 4, 14));
			write_reg((top >> 2) & 3, bits(op, 0, 4), v);
		}
		else if (top >= 0x40 && top <= 0x4f) { char v[24]; std::snprintf(v, sizeof(v), "%u", bits(op, 4, 16)); write_reg(0, bits(op, 0, 4), v); }
		else if (top >= 0x50 && top <= 0x7f)
		{
			const char *rdf = top < 0x60 ? "j_pr2" : top < 0x70 ? "j_dr1" : "j_dr2";
			const char *wrf = top < 0x60 ? "j_pw2" : top < 0x70 ? "j_dw1" : "j_dw2";
			if (top & 8) put("\tc->%s(0x%06Xu, %s, %s);\n\tc->%s(0x%06Xu);\n", wrf, op, read_reg(0, bits(op, 4, 4)).c_str(), P().c_str(), arith(top), op);
			else
			{
				put("\tc->%s(0x%06Xu);\n\t{ const int32_t v = int32_t(c->%s(0x%06Xu, %s));\n", arith(top), op, rdf, op, P().c_str());
				write_reg(0, bits(op, 4, 4), "v");
				put("\t}\n");
			}
		}
		else if (top >= 0x80 && top <= 0x8f)
		{
			put("\t{ const int32_t v = int32_t(c->j_dread(0x%04X, %s));\n", bits(op, 4, 14), P().c_str());
			write_reg((top >> 2) & 3, bits(op, 0, 4), "v");
			put("\t}\n");
		}
		else if (top >= 0x90 && top <= 0x9f) put("\tc->j_dwrite(0x%04X, uint32_t(%s), %s);\n", bits(op, 4, 14), read_reg((top >> 2) & 3, bits(op, 0, 4)).c_str(), P().c_str());
		else if (top >= 0xa0 && top <= 0xaf) put("\tc->j_dw1(0x%06Xu, %u, %s);\n", op, bits(op, 4, 16), P().c_str());
		else if (top >= 0xb0 && top <= 0xbf) put("\tc->j_dw2(0x%06Xu, %u, %s);\n", op, bits(op, 4, 16), P().c_str());
		else
		{
			static const char *const xr[4] = {"ax0", "ax1", "mx0", "mx1"}, *const yr[4] = {"ay0", "ay1", "my0", "my1"};
			put("\tc->%s(0x%06Xu);\n", (top & 2) ? "alu_op_ar" : "mac_op_mr", op);
			put("\tc->m_core.%s.u = uint16_t(c->j_dr1(0x%06Xu, %s));\n", xr[(top >> 2) & 3], op, P().c_str());
			put("\tc->m_core.%s.u = uint16_t(c->j_pr2(0x%06Xu, %s));\n", yr[(top >> 4) & 3], op >> 4, P().c_str());
		}

		pending++;
		if (part) o += "\tpend++;\n";
		if (i + 1 == n || part)
		{
			// the block's end (in a run: after any instruction, when the run ends there): its instructions are counted
			if (i + 1 == n) put("\tc->m_icount -= %s;\n", P().c_str());
			else put("\tif (to == %d)\n\t{\n\t\tc->m_icount -= pend;\n", i + 1);
			const char *in = i + 1 == n ? "\t" : "\t\t";
			if (data_write_op && !pc_current) put("%sif (c->m_jit_break) return;\n", in);
			if (!pc_current) put("%sc->m_pc = 0x%04X;\n", in, a + 1);
			if (i + 1 != n) o += "\t\treturn;\n\t}\n";
		}
		if (i + 1 != n)
		{
			if (may_leave) put("\tif (c->m_pc != 0x%04X) { c->m_icount -= %s; return; }\n", a + 1, P().c_str());
			if (data_write_op) put("\tif (c->m_jit_break) { c->m_icount -= %s; return; }\n", P().c_str());
		}
	}
	o += "}\n";
}

// The places of the members the blocks use, as the checks a generated file makes when it is compiled; and a number made
// of them and the object's size, which a set carries: a module made by another build of the program is not loaded
// (recomp_module.cpp).
std::string adsp21xx_device::recomp_layout_text()
{
	char buf[256];
	std::string layout;
#define RC_AT(m) std::snprintf(buf, sizeof(buf), "\tstatic_assert(offsetof(D, " #m ") == %zu, \"the core's layout: " #m "\");\n", offsetof(adsp21xx_device, m)); layout += buf;
	RC_AT(m_pc) RC_AT(m_ppc) RC_AT(m_loop) RC_AT(m_astat) RC_AT(m_idle) RC_AT(m_core) RC_AT(m_icount) RC_AT(m_condition_table) RC_AT(m_jit_break)
	RC_AT(m_bus) RC_AT(m_i) RC_AT(m_chip_type) RC_AT(on_sport_tx) RC_AT(on_sport_rx) RC_AT(on_timer_enable) RC_AT(m_jit_blocks) RC_AT(m_jit_loopend)
#undef RC_AT
	return layout;
}

uint32_t adsp21xx_device::recomp_layout()
{
	return hash32(recomp_layout_text() + std::to_string(sizeof(adsp21xx_device)));
}

bool adsp21xx_device::recomp_write(const char *path, const char *name, int parts) const
{
	std::vector<RecompKey> keys = m_recomp_kept;
	for (size_t i = 1; i < m_jit_blocks.size(); i++)
	{
		const JitBlock &b = m_jit_blocks[i];
		if (b.count == 0) continue;
		RecompKey k{};
		k.pc = b.pc; k.count = b.count; k.loopmask = b.loopmask;
		std::memcpy(k.words, b.words, sizeof(k.words));
		keys.push_back(k);
	}
	std::sort(keys.begin(), keys.end());
	keys.erase(std::unique(keys.begin(), keys.end(), [](const RecompKey &a, const RecompKey &b) { return !(a < b) && !(b < a); }), keys.end());
	if (keys.empty() || parts < 1) return false;
	const bool is2181 = m_chip_type >= CHIP_TYPE_ADSP2181;
	const std::string id = ident(name);
	// (the copy's layout must be this program's: see tms320c3x_recomp.cpp)
	char buf[256];
	std::snprintf(buf, sizeof(buf), "#define CRUISN_RC_COPY\n#define CRUISN_RC_FUNCTION_SIZE %zu\n#define CRUISN_RC_FUNCTION_ALIGN %zu\n",
	              sizeof(on_sport_tx), alignof(decltype(on_sport_tx)));
	const std::string defines = buf;
	const std::string layout = recomp_layout_text();
	const size_t per = (keys.size() + size_t(parts) - 1) / size_t(parts);
	for (int part = 0; part < parts; part++)
	{
		const size_t lo = std::min(keys.size(), size_t(part) * per), hi = std::min(keys.size(), lo + per);
		const unsigned tag = hash32("dcs/" + id + "/" + std::to_string(part)) & 0x7fffffffu;
		std::string o;
		char line[4096];
		std::snprintf(line, sizeof(line),
			"// The sound program of %s, recompiled from the ROMs by the headless tool (tools/recomp): part %d of %d, %zu blocks.\n"
			"// Generated while the program was built; not to be edited, not to be handed out (it is the game's code).\n"
			"//\n"
			"// The core is included here a second time under a name of this file's own (adsp_core_%08X), so that the\n"
			"// compiler builds its routines into the blocks; its layout is the core's, which the blocks are given.\n"
			"%s"
			"#include \"cpu/adsp2100/adsp_recomp_registry.h\"\n"
			"#define adsp21xx_device adsp_core_%08X\n"
			"#define ADSP_RC_COPY\n"
			"#include \"cpu/adsp2100/adsp2100.cpp\"\n"
			"#undef ADSP_RC_COPY\n"
			"#undef adsp21xx_device\n\n"
			"template <> struct adsp_recomp_part<0x%08Xu>\n{\n\tusing D = adsp_core_%08X;\n\tstatic_assert(sizeof(D) == %zu, \"the core's layout\");\n",
			name, part + 1, parts, hi - lo, tag, defines.c_str(), tag, tag, tag, sizeof(adsp21xx_device));
		o += line;
		o += layout;
		std::vector<std::string> names;
		for (size_t i = lo; i < hi; i++)
		{
			char fname[64];
			std::snprintf(fname, sizeof(fname), "b%04X_%u_%X_%zu", keys[i].pc, keys[i].count, keys[i].loopmask, i);
			names.push_back(fname);
			emit_block(o, keys[i], fname, is2181, false);
			emit_block(o, keys[i], fname, is2181, true);
		}
		std::snprintf(line, sizeof(line), "};\n\nnamespace {\nusing P = adsp_recomp_part<0x%08Xu>;\nconst uint32_t kWords[] = {\n", tag); o += line;
		for (size_t i = lo; i < hi; i++)
		{
			o += "\t";
			for (uint32_t w = 0; w < keys[i].count; w++) { std::snprintf(line, sizeof(line), "0x%06Xu,", keys[i].words[w]); o += line; }
			o += "\n";
		}
		o += "};\nconst AdspRecompBlock kBlocks[] = {\n";
		size_t at = 0;
		for (size_t i = lo; i < hi; i++)
		{
			std::snprintf(line, sizeof(line), "\t{0x%04Xu, %u, 0x%08Xu, kWords + %zu, &P::%s, &P::%s_p},\n", keys[i].pc, keys[i].count, keys[i].loopmask, at, names[i - lo].c_str(), names[i - lo].c_str());
			o += line;
			at += keys[i].count;
		}
		std::snprintf(line, sizeof(line), "};\nAdspRecompSet kSet = {\"%s\", kBlocks, %zu, nullptr, 0x%08Xu};\n[[maybe_unused]] const int kRegistered = (adsp_recomp_register(&kSet), 0);\n}\n", name, hi - lo, recomp_layout());
		o += line;
		const std::string file = std::string(path) + "_" + std::to_string(part) + ".cpp";
		std::string old;
		if (FILE *f = std::fopen(file.c_str(), "rb"))
		{
			char buf[65536]; size_t got;
			while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) old.append(buf, got);
			std::fclose(f);
		}
		if (old == o) continue;
		FILE *f = std::fopen(file.c_str(), "wb");
		if (!f) return false;
		std::fwrite(o.data(), 1, o.size(), f);
		std::fclose(f);
	}
	std::fprintf(stderr, "recompiled %zu blocks of the sound program of %s into %d files %s_*.cpp\n", keys.size(), name, parts, path);
	return true;
}
