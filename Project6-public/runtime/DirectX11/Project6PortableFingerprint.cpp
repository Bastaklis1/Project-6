// Project6PortableFingerprint.cpp - see Project6PortableFingerprint.h and DESIGN.md (spec: "portable-flow v1").
#include "Project6PortableFingerprint.h"

#include <cstring>

namespace project6 {
namespace {

// ---------------------------------------------------------------- name tables (generated from the reference)
static const char* const kOpcodeNames[217] = {
	"add", "and", "break", "breakc", "call", "callc",
	"case", "continue", "continuec", "cut", "default", "deriv_rtx",
	"deriv_rty", "discard", "div", "dp2", "dp3", "dp4",
	"else", "emit", "emitthencut", "endif", "endloop", "endswitch",
	"eq", "exp", "frc", "ftoi", "ftou", "ge",
	"iadd", "if", "ieq", "ige", "ilt", "imad",
	"imax", "imin", "imul", "ine", "ineg", "ishl",
	"ishr", "itof", "label", "ld", "ld_ms", "log",
	"loop", "lt", "mad", "min", "max", "customdata",
	"mov", "movc", "mul", "ne", "nop", "not",
	"or", "resinfo", "ret", "retc", "round_ne", "round_ni",
	"round_pi", "round_z", "rsq", "sample", "sample_c", "sample_c_lz",
	"sample_l", "sample_d", "sample_b", "sqrt", "switch", "sincos",
	"udiv", "ult", "uge", "umul", "umad", "umax",
	"umin", "ushr", "utof", "xor", "dcl_resource", "dcl_constant_buffer",
	"dcl_sampler", "dcl_index_range", "dcl_gs_output_primitive_topology", "dcl_gs_input_primitive", "dcl_max_output_vertex_count", "dcl_input",
	"dcl_input_sgv", "dcl_input_siv", "dcl_input_ps", "dcl_input_ps_sgv", "dcl_input_ps_siv", "dcl_output",
	"dcl_output_sgv", "dcl_output_siv", "dcl_temps", "dcl_indexable_temp", "dcl_global_flags", "d3d10_reserved",
	"lod", "gather4", "sample_pos", "sample_info", "d3d11_reserved", "hs_decls",
	"hs_control_point_phase", "hs_fork_phase", "hs_join_phase", "emit_stream", "cut_stream", "emitthencut_stream",
	"interface_call", "bufinfo", "deriv_rtx_coarse", "deriv_rtx_fine", "deriv_rty_coarse", "deriv_rty_fine",
	"gather4_c", "gather4_po", "gather4_po_c", "rcp", "f32tof16", "f16tof32",
	"uaddc", "usubb", "countbits", "firstbit_hi", "firstbit_lo", "firstbit_shi",
	"ubfe", "ibfe", "bfi", "bfrev", "swapc", "dcl_stream",
	"dcl_function_body", "dcl_function_table", "dcl_interface", "dcl_input_control_point_count", "dcl_output_control_point_count", "dcl_tess_domain",
	"dcl_tess_partitioning", "dcl_tess_output_primitive", "dcl_hs_max_tessfactor", "dcl_hs_fork_phase_instance_count", "dcl_hs_join_phase_instance_count", "dcl_thread_group",
	"dcl_uav_typed", "dcl_uav_raw", "dcl_uav_structured", "dcl_tgsm_raw", "dcl_tgsm_structured", "dcl_resource_raw",
	"dcl_resource_structured", "ld_uav_typed", "store_uav_typed", "ld_raw", "store_raw", "ld_structured",
	"store_structured", "atomic_and", "atomic_or", "atomic_xor", "atomic_cmp_store", "atomic_iadd",
	"atomic_imax", "atomic_imin", "atomic_umax", "atomic_umin", "imm_atomic_alloc", "imm_atomic_consume",
	"imm_atomic_iadd", "imm_atomic_and", "imm_atomic_or", "imm_atomic_xor", "imm_atomic_exch", "imm_atomic_cmp_exch",
	"imm_atomic_imax", "imm_atomic_imin", "imm_atomic_umax", "imm_atomic_umin", "sync", "dadd",
	"dmax", "dmin", "dmul", "deq", "dge", "dlt",
	"dne", "dmov", "dmovc", "dtof", "ftod", "eval_snapped",
	"eval_sample_index", "eval_centroid", "dcl_gs_instance_count", "abort", "debugbreak", "ddiv",
	"dfma", "drcp", "msad", "dtoi", "dtou", "itod",
	"utod",
};

static const char* const kKindNames[41] = {
	"r", "v", "o", "x", "imm", "imm64",
	"s", "t", "cb", "icb", "label", "vPrim",
	"oDepth", "null", "rast", "oMask", "stream", "fb",
	"ft", "iface", "fin", "fout", "vOutCPID", "vForkID",
	"vJoinID", "vicp", "vocp", "vpc", "vDomain", "this",
	"u", "g", "vThreadID", "vThreadGroupID", "vThreadIDInGroup", "vCoverage",
	"vThreadIDInGroupFlat", "vGSInst", "oDepthGE", "oDepthLE", "cycle",
};

constexpr uint32_t kOpcodeNameCount = sizeof(kOpcodeNames) / sizeof(kOpcodeNames[0]);
constexpr uint32_t kKindNameCount = sizeof(kKindNames) / sizeof(kKindNames[0]);

// ---------------------------------------------------------------- limits
constexpr uint32_t kMaxChunks = 256;
constexpr uint32_t kMaxProgramDwords = 1u << 22;  // 16 MB of tokens
constexpr uint32_t kMaxRegister = 4095;           // dcl_temps / dcl_indexable_temp architectural limit
constexpr uint32_t kAnonymousRegister = 4096;     // index-less temp operand (seen in hand-assembled shaders)
constexpr int kMaxOperandDepth = 2;               // relative-index operand nesting

constexpr uint64_t kFnvOffset = 0xcbf29ce484222325ull;
constexpr uint64_t kFnvPrime = 0x100000001b3ull;

inline uint32_t Rd32(const uint8_t* p) {  // alignment- and endian-safe
	return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
		(static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline bool IsDeclaration(uint32_t op) {
	return (op >= 88 && op <= 107) || (op >= 143 && op <= 162) || op == 206;
}

// ---------------------------------------------------------------- small fixed text buffer for one operand
struct Buf {
	char d[160];
	uint32_t n = 0;
	bool overflow = false;
	void Put(char c) { if (n < sizeof(d)) d[n++] = c; else overflow = true; }
	void Put(const char* s) { while (*s) Put(*s++); }
	void Append(const Buf& o) { for (uint32_t i = 0; i < o.n; ++i) Put(o.d[i]); if (o.overflow) overflow = true; }
	void PutUInt(uint32_t v) {
		char t[12]; int k = 0;
		do { t[k++] = static_cast<char>('0' + v % 10); v /= 10; } while (v);
		while (k) Put(t[--k]);
	}
	void PutHex8(uint32_t v) {
		static const char D[] = "0123456789abcdef";
		for (int sh = 28; sh >= 0; sh -= 4) Put(D[(v >> sh) & 0xF]);
	}
	void PutInt(int v) {
		if (v < 0) { Put('-'); PutUInt(static_cast<uint32_t>(-v)); } else PutUInt(static_cast<uint32_t>(v));
	}
};

inline void PutSuffix(Buf& b, const Buf& modb, const char* sel, uint32_t nsel) {
	b.Append(modb);
	if (nsel) { b.Put('.'); b.Put(sel); }
}

// "[rel]" when any index is relative, "[<n>]" when exact is wanted and valid, else "[k]".
inline void PutElem(Buf& b, bool anyRel, bool exact, uint32_t idx) {
	if (anyRel) b.Put("[rel]");
	else if (exact) { b.Put('['); b.PutUInt(idx); b.Put(']'); }
	else b.Put("[k]");
}

const char* ImmBucket(uint32_t v) {
	switch (v) {
	case 0x00000000u: return "z";
	case 0x3f800000u: return "f1";
	case 0xbf800000u: return "f-1";
	case 0xffffffffu: return "i-1";
	case 0x00000001u: return "i1";
	default: return "o";
	}
}

// ---------------------------------------------------------------- the walker
struct Walker {
	const uint8_t* prog = nullptr;  // first dword of the program (version token)
	uint32_t total = 0;             // program length in dwords (validated <= chunk size)
	uint16_t tmap[kAnonymousRegister + 1];  // register -> canonical ordinal, 0xFFFF = unseen
	uint16_t xmap[kAnonymousRegister + 1];
	uint32_t tcount = 0, xcount = 0;
	uint64_t hash = kFnvOffset;    // pf
	uint64_t hashC = kFnvOffset;   // pfc
	std::string* text = nullptr;
	std::string* textC = nullptr;
	bool firstLine = true;

	Walker() { std::memset(tmap, 0xFF, sizeof(tmap)); std::memset(xmap, 0xFF, sizeof(xmap)); }

	uint32_t W(uint32_t i) const { return Rd32(prog + 4u * static_cast<size_t>(i)); }

	void EmitP(const char* s, size_t n) {
		for (size_t i = 0; i < n; ++i) { hash ^= static_cast<uint8_t>(s[i]); hash *= kFnvPrime; }
		if (text) text->append(s, n);
	}
	void EmitC(const char* s, size_t n) {
		for (size_t i = 0; i < n; ++i) { hashC ^= static_cast<uint8_t>(s[i]); hashC *= kFnvPrime; }
		if (textC) textC->append(s, n);
	}
	void Emit(const char* s, size_t n) { EmitP(s, n); EmitC(s, n); }  // text shared by both variants
	void Emit(const char* s) { Emit(s, std::strlen(s)); }

	uint32_t Ordinal(uint16_t* table, uint32_t& count, uint32_t reg) {
		if (table[reg] == 0xFFFF) table[reg] = static_cast<uint16_t>(count++);
		return table[reg];
	}

	// Parses one operand starting at dword q (bounded by `end`, the end of the current instruction) and writes its
	// canonical text to `out`. Nested relative-index operands are parsed (they affect temp renaming order exactly like
	// the reference) but their own text is discarded.
	// `out` receives the pf text, `outc` the pfc text.
	bool Operand(uint32_t& q, uint32_t end, int depth, Buf& out, Buf& outc) {
		if (depth > kMaxOperandDepth || q >= end) return false;
		const uint32_t t = W(q++);
		const uint32_t ncomp = t & 3, selmode = (t >> 2) & 3, cdata = (t >> 4) & 0xFF;
		const uint32_t otype = (t >> 12) & 0xFF, dim = (t >> 20) & 3;
		const uint32_t reps[3] = { (t >> 22) & 7, (t >> 25) & 7, (t >> 28) & 7 };
		uint32_t ext = t >> 31, mod = 0;
		while (ext) {
			if (q >= end) return false;
			const uint32_t et = W(q++);
			if ((et & 0x3F) == 1) mod = (et >> 6) & 0xFF;
			ext = et >> 31;
		}
		// modifier text
		Buf modb;
		switch (mod) {
		case 0: break;
		case 1: modb.Put("neg"); break;
		case 2: modb.Put("abs"); break;
		case 3: modb.Put("absneg"); break;
		default: modb.Put("mod"); modb.PutUInt(mod); break;
		}
		// component selection text
		char sel[5] = { 0, 0, 0, 0, 0 }; uint32_t nsel = 0;
		if (ncomp == 2) {
			static const char L[4] = { 'x', 'y', 'z', 'w' };
			if (selmode == 0) { for (uint32_t i = 0; i < 4; ++i) if (cdata & (1u << i)) sel[nsel++] = L[i]; }
			else if (selmode == 1) { for (uint32_t i = 0; i < 4; ++i) sel[nsel++] = L[(cdata >> (2 * i)) & 3]; }
			else if (selmode == 2) { sel[nsel++] = L[cdata & 3]; }
		}
		sel[nsel] = 0;

		uint32_t immv[4] = { 0, 0, 0, 0 }; uint32_t nimm = 0;
		if (otype == 4 || otype == 5) {
			uint32_t n;
			if (ncomp == 1) n = 1; else if (ncomp == 2) n = 4; else return false;
			if (otype == 5 && ncomp == 1) n = 2;
			if (n > end - q) return false;
			for (uint32_t i = 0; i < n; ++i) immv[i] = W(q + i);
			nimm = n; q += n;
		}
		uint32_t idxImm[3] = { 0, 0, 0 }; bool hasImm[3] = { false, false, false }; bool anyRel = false;
		for (uint32_t d = 0; d < dim; ++d) {
			const uint32_t rep = reps[d];
			if (rep > 4) return false;
			if (rep == 0 || rep == 3) {
				if (q >= end) return false;
				if (rep == 0) { idxImm[d] = W(q); hasImm[d] = true; }
				q += 1;
			} else if (rep == 1 || rep == 4) {
				if (end - q < 2) return false;
				q += 2;
			}
			if (rep >= 2) {  // 2, 3, 4 carry a relative operand
				anyRel = true;
				Buf discard, discardC;
				if (!Operand(q, end, depth + 1, discard, discardC)) return false;
			}
		}

		if (nimm) {
			out.Put("imm["); outc.Put("imm[");
			for (uint32_t i = 0; i < nimm; ++i) {
				if (i) { out.Put(','); outc.Put(','); }
				out.Put(ImmBucket(immv[i]));
				outc.PutHex8(immv[i]);
			}
			out.Put(']'); out.Append(modb);
			outc.Put(']'); outc.Append(modb);
			return !out.overflow && !outc.overflow;
		}
		// Exact element index of the LAST index dimension (used by pfc only), valid when that index is a plain immediate.
		const bool lastImm = dim >= 1 && hasImm[dim - 1];
		const uint32_t lastIdx = dim >= 1 ? idxImm[dim - 1] : 0;
		if (otype == 0 || otype == 3) {  // r, x : canonical renaming
			uint32_t reg;
			if (dim == 0) reg = kAnonymousRegister;
			else if (!hasImm[0] || idxImm[0] > kMaxRegister) return false;
			else reg = idxImm[0];
			const uint32_t ord = otype == 0 ? Ordinal(tmap, tcount, reg) : Ordinal(xmap, xcount, reg);
			const char kc = otype == 0 ? 'r' : 'x';
			out.Put(kc); out.PutUInt(ord); PutSuffix(out, modb, sel, nsel);
			outc.Put(kc); outc.PutUInt(ord); PutSuffix(outc, modb, sel, nsel);
			if (otype == 3 && dim >= 2) { PutElem(out, anyRel, false, 0); PutElem(outc, anyRel, lastImm, lastIdx); }
			return !out.overflow && !outc.overflow;
		}
		if (otype == 8) {  // cb: slot kept; element dropped in pf, exact in pfc
			out.Put("cb"); outc.Put("cb");
			if (dim >= 1 && hasImm[0]) { out.PutUInt(idxImm[0]); outc.PutUInt(idxImm[0]); }
			PutElem(out, anyRel, false, 0);
			PutElem(outc, anyRel, dim >= 2 && lastImm, lastIdx);
		} else if (otype == 9) {  // icb: element dropped in pf, exact in pfc
			out.Put("icb"); outc.Put("icb");
			PutElem(out, anyRel, false, 0);
			PutElem(outc, anyRel, lastImm, lastIdx);
		} else {
			for (Buf* b : { &out, &outc }) {
				if (otype < kKindNameCount) b->Put(kKindNames[otype]); else { b->Put("op"); b->PutUInt(otype); }
				if (dim >= 1 && hasImm[0]) b->PutUInt(idxImm[0]);
			}
		}
		PutSuffix(out, modb, sel, nsel);
		PutSuffix(outc, modb, sel, nsel);
		return !out.overflow && !outc.overflow;
	}
};

} // namespace

// ---------------------------------------------------------------- public API
const char* PortableFlowStatusName(PortableFlowStatus s) {
	switch (s) {
	case PortableFlowStatus::Ok: return "ok";
	case PortableFlowStatus::Truncated: return "truncated";
	case PortableFlowStatus::NotDxbc: return "not_dxbc";
	case PortableFlowStatus::TooManyChunks: return "too_many_chunks";
	case PortableFlowStatus::BadContainerSize: return "bad_container_size";
	case PortableFlowStatus::BadChunkOffset: return "bad_chunk_offset";
	case PortableFlowStatus::BadChunkSize: return "bad_chunk_size";
	case PortableFlowStatus::NoShaderChunk: return "no_shader_chunk";
	case PortableFlowStatus::BadProgramLength: return "bad_program_length";
	case PortableFlowStatus::BadInstruction: return "bad_instruction";
	case PortableFlowStatus::BadOperand: return "bad_operand";
	default: return "internal";
	}
}

const char* PortableFlowOpcodeName(uint32_t opcode) { return opcode < kOpcodeNameCount ? kOpcodeNames[opcode] : nullptr; }
const char* PortableFlowOperandKindName(uint32_t kindId) { return kindId < kKindNameCount ? kKindNames[kindId] : nullptr; }

PortableFlowResult ComputePortableFlow(const void* bytes, size_t length, std::string* canonicalText, std::string* constsText) noexcept {
	PortableFlowResult r;
	auto fail = [&r](PortableFlowStatus s) { r.status = s; r.hash = 0; r.hashConsts = 0; r.instructionCount = 0; return r; };
	try {
		if (canonicalText) canonicalText->clear();
		if (constsText) constsText->clear();
		if (!bytes || length < 32) return fail(PortableFlowStatus::Truncated);
		const uint8_t* b = static_cast<const uint8_t*>(bytes);
		if (std::memcmp(b, "DXBC", 4) != 0) return fail(PortableFlowStatus::NotDxbc);
		const uint32_t container = Rd32(b + 24), count = Rd32(b + 28);
		if (count > kMaxChunks) return fail(PortableFlowStatus::TooManyChunks);
		const uint32_t tableEnd = 32u + 4u * count;
		if (container > length || container < tableEnd) return fail(PortableFlowStatus::BadContainerSize);

		const uint8_t* chunk = nullptr; uint32_t chunkSize = 0;
		for (uint32_t i = 0; i < count && !chunk; ++i) {
			const uint32_t off = Rd32(b + 32 + 4u * i);
			if (off < tableEnd || off > container || container - off < 8) return fail(PortableFlowStatus::BadChunkOffset);
			const uint32_t size = Rd32(b + off + 4);
			if (size > container - off - 8) return fail(PortableFlowStatus::BadChunkSize);
			if (std::memcmp(b + off, "SHEX", 4) == 0 || std::memcmp(b + off, "SHDR", 4) == 0) {
				if ((size & 3) != 0 || size < 8) return fail(PortableFlowStatus::BadProgramLength);
				chunk = b + off + 8; chunkSize = size;
			}
		}
		if (!chunk) return fail(PortableFlowStatus::NoShaderChunk);

		Walker s;
		s.prog = chunk; s.text = canonicalText; s.textC = constsText;
		const uint32_t ver = s.W(0);
		s.total = s.W(1);
		if (s.total < 2 || s.total > chunkSize / 4 || s.total > kMaxProgramDwords) return fail(PortableFlowStatus::BadProgramLength);

		uint32_t p = 2, ninst = 0, ndecl = 0;
		while (p < s.total) {
			const uint32_t t = s.W(p);
			const uint32_t op = t & 0x7FF;
			uint32_t ln = (t >> 24) & 0x7F;
			if (op == 53) {  // customdata (e.g. immediate constant buffer): length is the 2nd dword
				if (p + 1 >= s.total) return fail(PortableFlowStatus::BadInstruction);
				ln = s.W(p + 1);
				if (ln < 2 || ln > s.total - p) return fail(PortableFlowStatus::BadInstruction);
				p += ln; ++ndecl;
				continue;
			}
			if (ln < 1 || ln > s.total - p) return fail(PortableFlowStatus::BadInstruction);
			const uint32_t end = p + ln;
			uint32_t q = p + 1;
			uint32_t ext = t >> 31; bool haveOffs = false; int offs[3] = { 0, 0, 0 };
			while (ext) {
				if (q >= end) return fail(PortableFlowStatus::BadInstruction);
				const uint32_t et = s.W(q++);
				if ((et & 0x3F) == 1) {  // sample controls: signed 4-bit texel offsets u, v, w
					haveOffs = true;
					for (int k = 0; k < 3; ++k) { int v = static_cast<int>((et >> (9 + 4 * k)) & 0xF); offs[k] = (v & 8) ? v - 16 : v; }
				}
				ext = et >> 31;
			}
			if (IsDeclaration(op)) { p = end; ++ndecl; continue; }

			if (!s.firstLine) s.Emit("\n", 1);
			s.firstLine = false;
			if (op < kOpcodeNameCount) s.Emit(kOpcodeNames[op]);
			else { Buf n; n.Put("op"); n.PutUInt(op); s.Emit(n.d, n.n); }
			Buf flags;
			if ((t >> 13) & 1) flags.Put("_sat");
			if ((op == 3 || op == 5 || op == 8 || op == 13 || op == 31 || op == 63) && ((t >> 18) & 1)) flags.Put("_nz");
			uint32_t low = 0;
			if (op == 61) low = (t >> 11) & 3; else if (op == 190) low = (t >> 11) & 0xF;
			if (low) { flags.Put('_'); flags.PutUInt(low); }
			if (haveOffs) { flags.Put("@o"); flags.PutInt(offs[0]); flags.Put(','); flags.PutInt(offs[1]); flags.Put(','); flags.PutInt(offs[2]); }
			s.Emit(flags.d, flags.n);
			s.Emit(" ", 1);
			bool firstOp = true;
			while (q < end) {
				Buf o, oc;
				if (!s.Operand(q, end, 0, o, oc)) return fail(PortableFlowStatus::BadOperand);
				if (!firstOp) s.Emit(" ", 1);
				firstOp = false;
				s.EmitP(o.d, o.n);
				s.EmitC(oc.d, oc.n);
			}
			++ninst; p = end;
		}
		r.status = PortableFlowStatus::Ok; r.hash = s.hash; r.hashConsts = s.hashC; r.instructionCount = ninst; r.declarationCount = ndecl;
		r.programType = (ver >> 16) & 0xFFFF; r.versionMajor = (ver >> 4) & 0xF; r.versionMinor = ver & 0xF;
		return r;
	} catch (...) {
		return fail(PortableFlowStatus::Internal);
	}
}

} // namespace project6
