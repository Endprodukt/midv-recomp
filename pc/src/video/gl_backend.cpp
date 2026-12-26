// OpenGL 4.5 core backend
#include "video_backend.h"

#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../calltrace.h"
#include "shader_src.h"

#pragma comment(lib, "opengl32.lib")
#ifndef GL_SCISSOR_TEST
#define GL_SCISSOR_TEST 0x0C11
#endif

namespace {

// ---- minimal GL loader ----------------------------------------------------------------------
using GLchar_ = char;
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_ARRAY_BUFFER 0x8892
#define GL_UNIFORM_BUFFER 0x8A11
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_DEPTH_CLAMP 0x864F
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#ifndef GL_LINEAR_MIPMAP_LINEAR
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#endif
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_TEXTURE0 0x84C0
#define GL_RGBA8 0x8058
#define GL_COMPRESSED_RGBA_BPTC_UNORM 0x8E8C
#define GL_R8UI 0x8232
#define GL_R16UI 0x8234
#define GL_RED_INTEGER 0x8D94
#define GL_BGRA 0x80E1
#define GL_UNSIGNED_INT_8_8_8_8_REV 0x8367
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TRIANGLE_STRIP 0x0005
#define GL_MAX_TEXTURE_SIZE_ 0x0D33
#define GL_R8 0x8229
#define GL_TEXTURE_2D_ARRAY 0x8C1A
#define GL_R32UI 0x8236
#define GL_SRC1_COLOR 0x88F9
#define GL_SHADER_STORAGE_BUFFER 0x90D2
#define GL_DEPTH_COMPONENT32F 0x8CAC

#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

#define GL_FUNCS(X)                                                                                     \
	X(GLuint, glCreateShader, (GLenum))                                                                 \
	X(void, glShaderSource, (GLuint, GLsizei, const GLchar_ *const *, const GLint *))                   \
	X(void, glCompileShader, (GLuint))                                                                  \
	X(void, glGetShaderiv, (GLuint, GLenum, GLint *))                                                   \
	X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar_ *))                                \
	X(void, glDeleteShader, (GLuint))                                                                   \
	X(GLuint, glCreateProgram, ())                                                                      \
	X(void, glAttachShader, (GLuint, GLuint))                                                           \
	X(void, glLinkProgram, (GLuint))                                                                    \
	X(void, glGetProgramiv, (GLuint, GLenum, GLint *))                                                  \
	X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei *, GLchar_ *))                               \
	X(void, glUseProgram, (GLuint))                                                                     \
	X(void, glGenVertexArrays, (GLsizei, GLuint *))                                                     \
	X(void, glBindVertexArray, (GLuint))                                                                \
	X(void, glGenBuffers, (GLsizei, GLuint *))                                                          \
	X(void, glBindBuffer, (GLenum, GLuint))                                                             \
	X(void, glBufferData, (GLenum, ptrdiff_t, const void *, GLenum))                                    \
	X(void, glBufferSubData, (GLenum, ptrdiff_t, ptrdiff_t, const void *))                             \
	X(void, glBindBufferBase, (GLenum, GLuint, GLuint))                                                 \
	X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))           \
	X(void, glVertexAttribIPointer, (GLuint, GLint, GLenum, GLsizei, const void *))                     \
	X(void, glVertexAttribDivisor, (GLuint, GLuint))                                                    \
	X(void, glEnableVertexAttribArray, (GLuint))                                                        \
	X(void, glDrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei))                                   \
	X(void, glTextureBarrier, ())                                                                       \
	X(void, glGenFramebuffers, (GLsizei, GLuint *))                                                     \
	X(void, glBindFramebuffer, (GLenum, GLuint))                                                        \
	X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))                            \
	X(GLenum, glCheckFramebufferStatus, (GLenum))                                                       \
	X(void, glActiveTexture, (GLenum))                                                                  \
	X(void, glTexStorage2D, (GLenum, GLsizei, GLenum, GLsizei, GLsizei))                                \
	X(void, glTexStorage3D, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei))                       \
	X(void, glTexSubImage3D, (GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void *)) \
	X(void, glCompressedTexSubImage3D, (GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLsizei, const void *)) \
	X(void, glGenQueries, (GLsizei, GLuint *))                                                          \
	X(void, glBeginQuery, (GLenum, GLuint))                                                             \
	X(void, glEndQuery, (GLenum))                                                                       \
	X(void, glGetQueryObjectiv, (GLuint, GLenum, GLint *))                                              \
	X(void, glGetQueryObjectui64v, (GLuint, GLenum, unsigned long long *))                              \
	X(void, glQueryCounter, (GLuint, GLenum))                                                           \
	X(void, glGetInteger64v, (GLenum, long long *))                                                     \
	X(void *, glFenceSync, (GLenum, GLbitfield))                                                        \
	X(GLenum, glClientWaitSync, (void *, GLbitfield, unsigned long long))                               \
	X(void, glDeleteSync, (void *))                                                                     \
	X(void, glCopyImageSubData, (GLuint, GLenum, GLint, GLint, GLint, GLint, GLuint, GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei)) \
	X(void, glBlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum))

#define X(ret, name, args) using PFN_##name = ret(APIENTRY *) args;
GL_FUNCS(X)
#undef X
// every GL call goes through the slow-call trace (calltrace.h): the loaded functions as objects that time the call...
template <class Sig> struct GlFn;
template <class R, class... A> struct GlFn<R(APIENTRY *)(A...)>
{
	R(APIENTRY *p)(A...) = nullptr;
	const char *nm = "";
	R operator()(A... a) const { CallScope s(nm, a...); return p(a...); }
};
#define X(ret, name, args) GlFn<PFN_##name> name{nullptr, #name};
GL_FUNCS(X)
#undef X
// ...and the OpenGL 1.1 functions of opengl32.dll, and the buffer swap, through a timed forwarder
#define glBindTexture(...) traced_call("glBindTexture", glBindTexture, __VA_ARGS__)
#define glBlendFunc(...) traced_call("glBlendFunc", glBlendFunc, __VA_ARGS__)
#define glClear(...) traced_call("glClear", glClear, __VA_ARGS__)
#define glClearColor(...) traced_call("glClearColor", glClearColor, __VA_ARGS__)
#define glDeleteTextures(...) traced_call("glDeleteTextures", glDeleteTextures, __VA_ARGS__)
#define glDisable(...) traced_call("glDisable", glDisable, __VA_ARGS__)
#define glEnable(...) traced_call("glEnable", glEnable, __VA_ARGS__)
#define glGenTextures(...) traced_call("glGenTextures", glGenTextures, __VA_ARGS__)
#define glGetIntegerv(...) traced_call("glGetIntegerv", glGetIntegerv, __VA_ARGS__)
#define glGetTexImage(...) traced_call("glGetTexImage", glGetTexImage, __VA_ARGS__)
#define glPixelStorei(...) traced_call("glPixelStorei", glPixelStorei, __VA_ARGS__)
#define glScissor(...) traced_call("glScissor", glScissor, __VA_ARGS__)
#define glTexParameteri(...) traced_call("glTexParameteri", glTexParameteri, __VA_ARGS__)
#define glTexSubImage2D(...) traced_call("glTexSubImage2D", glTexSubImage2D, __VA_ARGS__)
#define glViewport(...) traced_call("glViewport", glViewport, __VA_ARGS__)
#define glGetError() traced_call("glGetError", glGetError)
#define glFinish() traced_call("glFinish", glFinish)
#define glFlush() traced_call("glFlush", glFlush)
#define SwapBuffers(dc) traced_call("SwapBuffers", SwapBuffers, dc)

using PFNWGLCREATECONTEXTATTRIBSARB = HGLRC(WINAPI *)(HDC, HGLRC, const int *);
using PFNWGLSWAPINTERVALEXT = BOOL(WINAPI *)(int);

bool load_gl_functions()
{
#define X(ret, name, args)                                                     \
	name.p = reinterpret_cast<PFN_##name>(wglGetProcAddress(#name));           \
	if (!name.p) { std::fprintf(stderr, "GL: missing %s\n", #name); return false; }
	GL_FUNCS(X)
#undef X
	return true;
}

struct Params { float a[4]; float b[4]; float c[4]; };

class GlBackend final : public IVideoBackend
{
public:
	const char *name() const override { return "OpenGL 4.5"; }

	bool init(HWND hwnd, const VideoOptions &opt, std::string &err) override
	{
		m_hwnd = hwnd;
		m_opt = opt;
		m_opt.scale = std::clamp(m_opt.scale, 1, 16);
		m_dc = GetDC(hwnd);

		PIXELFORMATDESCRIPTOR pfd{};
		pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
		pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32;
		int pf = ChoosePixelFormat(m_dc, &pfd);
		if (!pf || !SetPixelFormat(m_dc, pf, &pfd)) { err = "OpenGL: pixel format failed"; return false; }

		HGLRC tmp = wglCreateContext(m_dc);
		wglMakeCurrent(m_dc, tmp);
		auto create_attribs = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARB>(wglGetProcAddress("wglCreateContextAttribsARB"));
		if (!create_attribs) { err = "OpenGL: wglCreateContextAttribsARB unavailable"; return false; }
		const int attribs[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 4, WGL_CONTEXT_MINOR_VERSION_ARB, 5,
		                       WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
		m_rc = create_attribs(m_dc, nullptr, attribs);
		wglMakeCurrent(nullptr, nullptr);
		wglDeleteContext(tmp);
		if (!m_rc) { err = "OpenGL 4.5 core context creation failed"; return false; }
		wglMakeCurrent(m_dc, m_rc);
		if (!load_gl_functions()) { err = "OpenGL: missing functions"; return false; }
		m_swap_interval = reinterpret_cast<PFNWGLSWAPINTERVALEXT>(wglGetProcAddress("wglSwapIntervalEXT"));
		if (m_swap_interval) m_swap_interval(m_opt.vsync ? 1 : 0);

		GLint maxtex = 0;
		glGetIntegerv(GL_MAX_TEXTURE_SIZE_, &maxtex);
		if (maxtex < 16384) { err = "OpenGL: GL_MAX_TEXTURE_SIZE < 16384"; return false; }

		if (!build_programs(err)) return false;
		create_resources();
		RECT r; GetClientRect(hwnd, &r);
		m_win_w = std::max<int>(r.right, 1); m_win_h = std::max<int>(r.bottom, 1);
		return true;
	}

	void shutdown() override
	{
		if (m_rc) { wglMakeCurrent(m_dc, m_rc); wglMakeCurrent(nullptr, nullptr); wglDeleteContext(m_rc); m_rc = nullptr; }
		if (m_dc) { ReleaseDC(m_hwnd, m_dc); m_dc = nullptr; }
	}

	void resize(int w, int h) override { m_win_w = std::max(w, 1); m_win_h = std::max(h, 1); }

	void set_options(const VideoOptions &o) override
	{
		CallPhase ph("options");
		bool rescale = o.scale != m_opt.scale || o.wide_margin != m_opt.wide_margin || mask_scale(o) != mask_scale(m_opt) || o.interpolate != m_opt.interpolate;
		m_opt = o;
		m_opt.scale = std::clamp(m_opt.scale, 1, 16);
		if (m_swap_interval) m_swap_interval(m_opt.vsync ? 1 : 0);
		if (rescale) create_pages();
		apply_page_filter();
	}

	void upload_palette(const uint32_t *argb, int first, int last) override
	{
		CallPhase ph("palette", m_tex_pal, ((last >> 8) - (first >> 8) + 1) * 1024);
		GpuScope gq(*this, GpuUpload);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_pal);
		int r0 = first >> 8, r1 = last >> 8;
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, r0, 256, r1 - r0 + 1, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, argb + r0 * 256);
	}

	bool init_replacements(int w, int h, int layers, bool bc7, int ref_w, int ref_h, int mips, int set) override
	{
		if (set > 0 && set < kReplSets)
		{
			Repl &r = m_repl_more[set - 1];
			if (r.tex) glDeleteTextures(1, &r.tex);
			while (glGetError()) {}
			glGenTextures(1, &r.tex);
			glBindTexture(GL_TEXTURE_2D_ARRAY, r.tex);
			r.w = w; r.h = h; r.mips = std::max(1, mips); r.bc7 = bc7;
			replacement_storage(w, h, layers, bc7, r.mips);
			return glGetError() == 0;
		}
		m_repl_mips = std::max(1, mips);
		if (m_tex_repl) glDeleteTextures(1, &m_tex_repl);
		if (m_tex_ref) glDeleteTextures(1, &m_tex_ref);
		m_tex_repl = m_tex_ref = 0;
		while (glGetError()) {}
		glGenTextures(1, &m_tex_repl);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);
		replacement_storage(w, h, layers, bc7, m_repl_mips);
		m_repl_bc7 = bc7;
		glGenTextures(1, &m_tex_ref);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_ref);
		glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, ref_w, ref_h, layers);
		glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		m_repl_w = w; m_repl_h = h; m_ref_w = ref_w; m_ref_h = ref_h;
		return glGetError() == 0;
	}

	// the bound array's levels and filter
	void replacement_storage(int w, int h, int layers, bool bc7, int mips)
	{
		glTexStorage3D(GL_TEXTURE_2D_ARRAY, mips, bc7 ? GL_COMPRESSED_RGBA_BPTC_UNORM : GL_RGBA8, w, h, layers);
		// smaller levels for what is far away, and the anisotropic filter for what is seen at a flat angle (the road)
		glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, mips > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
		if (mips > 1)
		{
			const bool ok = glGetError() == 0;
			glTexParameterf(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_ANISOTROPY, 16.0f);
			if (ok) while (glGetError()) {}   // (a driver without the filter: the levels alone)
		}
		glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}

	void upload_replacement(int layer, const uint8_t *data, int set) override
	{
		if (set > 0 && set < kReplSets)
		{
			const Repl &r = m_repl_more[set - 1];
			GpuScope gq(*this, GpuUpload);
			if (!r.tex) return;
			glActiveTexture(GL_TEXTURE0 + 2);
			glBindTexture(GL_TEXTURE_2D_ARRAY, r.tex);
			replacement_layer(r.w, r.h, r.mips, r.bc7, layer, data);
			return;
		}
		CallPhase ph("replace", layer, (long long)m_repl_w * m_repl_h * (m_repl_bc7 ? 1 : 4));
		GpuScope gq(*this, GpuUpload);
		if (!m_tex_repl || m_repl_w <= 0) return;
		glActiveTexture(GL_TEXTURE0 + 2);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);
		replacement_layer(m_repl_w, m_repl_h, m_repl_mips, m_repl_bc7, layer, data);
	}

	void replacement_layer(int w0, int h0, int mips, bool bc7, int layer, const uint8_t *data)
	{
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		for (int l = 0; l < mips; l++)
		{
			const int w = w0 >> l, h = h0 >> l;
			if (bc7) glCompressedTexSubImage3D(GL_TEXTURE_2D_ARRAY, l, 0, 0, layer, w, h, 1, GL_COMPRESSED_RGBA_BPTC_UNORM, w * h, data);
			else glTexSubImage3D(GL_TEXTURE_2D_ARRAY, l, 0, 0, layer, w, h, 1, GL_RGBA, GL_UNSIGNED_BYTE, data);
			data += size_t(w) * h * (bc7 ? 1 : 4);
		}
	}

	void upload_reference(int layer, const uint8_t *rgba) override
	{
		CallPhase ph("reference", layer, (long long)m_ref_w * m_ref_h * 4);
		GpuScope gq(*this, GpuUpload);
		if (!m_tex_ref || m_ref_w <= 0) return;
		glActiveTexture(GL_TEXTURE0 + 4);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_ref);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, m_ref_w, m_ref_h, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	}

	void upload_texture_rows(const uint8_t *ram, int first, int last) override
	{
		CallPhase ph("textures", m_tex_ram, (last - first + 1) * 256);
		GpuScope gq(*this, GpuUpload);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_ram);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first, 256, last - first + 1, GL_RED_INTEGER, GL_UNSIGNED_BYTE, ram + size_t(first) * 256);
	}

	void upload_overlay(int page, const uint16_t *layer, int first, int last) override
	{
		CallPhase ph("overlay", page, (last - first + 1) * 1024);
		GpuScope gq(*this, GpuOverlay);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_ovl);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first, 512, last - first + 1, GL_RED_INTEGER, GL_UNSIGNED_SHORT, layer + size_t(first) * 512);

		bind_page(page);
		glUseProgram(m_prog_ovl);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_pal);
		glActiveTexture(GL_TEXTURE0);
		glBindVertexArray(m_vao_empty);
		// three strips of the 512 px layer, each placed with its own offset (HUD placement)
		// (only in the top and bottom bands; the middle band is placed as a whole, so that text there is not cut apart)
		static const int cut[4] = {0, 171, 341, 512};
		static const int band[4] = {0, kHudBandTop, kHudBandBottom, 512};
		const float W = page_w_px();
		for (int b = 0; b < 3; b++)
			for (int k = 0; k < 3; k++)
			{
				const int off = b == 1 ? m_ovl_off[1] : m_ovl_off[k];
				float x0 = float(cut[k] + off), x1 = float(cut[k + 1] + off);
				float y0 = -1 + 2 * float(band[b]) / 512.0f, y1 = -1 + 2 * float(band[b + 1]) / 512.0f;
				set_params({-1 + 2 * x0 / W, y0, -1 + 2 * x1 / W, y1}, {float(cut[k]) / 512.0f, float(band[b]) / 512.0f, float(cut[k + 1]) / 512.0f, float(band[b + 1]) / 512.0f});
				glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
			}
	}

	void clear_margins(int page) override
	{
		CallPhase ph("margins", page);
		GpuScope gq(*this, GpuOverlay);
		if (m_opt.wide_margin <= 0) return;
		bind_page(page);
		const int m = m_opt.wide_margin * m_opt.scale;
		glEnable(GL_SCISSOR_TEST);
		glClearColor(0, 0, 0, 1);
		glScissor(0, 0, m, page_h());
		glClear(GL_COLOR_BUFFER_BIT);
		glScissor(page_w() - m, 0, m, page_h());
		glClear(GL_COLOR_BUFFER_BIT);
		glDisable(GL_SCISSOR_TEST);
	}

	void set_overlay_offsets(int l, int c, int r) override { m_ovl_off[0] = l; m_ovl_off[1] = c; m_ovl_off[2] = r; }
	void set_pillarbox(bool on) override { m_pillar = on; }
	bool m_pillar = false;
	void set_bezel(const Bezel *b) override
	{
		if (m_bezel_tex) { glDeleteTextures(1, &m_bezel_tex); m_bezel_tex = 0; }
		m_bezel = Bezel{};
		if (!b || b->rgba.empty()) return;
		m_bezel.w = b->w; m_bezel.h = b->h; m_bezel.sx = b->sx; m_bezel.sy = b->sy; m_bezel.sw = b->sw; m_bezel.sh = b->sh;   // (not its pixels)
		glGenTextures(1, &m_bezel_tex);
		glBindTexture(GL_TEXTURE_2D, m_bezel_tex);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, b->w, b->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, b->rgba.data());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	GLuint m_bezel_tex = 0;
	Bezel m_bezel;   // (the screen's place and the size; the pixels are in m_bezel_tex)
	// what draw() leaves out: the margins of a page drawn for the 4:3 picture, and the rows below the picture. A few arcade
	// pixels beyond the picture are drawn all the same, for the output filters that read past its edge
	static constexpr int kCropSlack = 8;
	bool m_page_cropped[3] = {false, false, false}, m_disp_cropped = false;
	int m_vis_rows = 512;
	// depth = place in the drawing order (see draw): 2^22 steps of the 24 bit depth buffer, then the buffer starts over
	static constexpr unsigned kDepthSteps = 1u << 22;
	static constexpr float kDepthStep = 2.0f / float(kDepthSteps);
	unsigned m_occ_base[3] = {0, 0, 0};
	int m_occ_left[3] = {0, 0, 0};         // announced quads (occlude) not drawn yet
	static constexpr float kOccluderArea = 4096.0f;   // bounding box, in arcade pixels: smaller quads are not worth a draw of their own
	GLuint m_depth_tex[3] = {0, 0, 0}, m_prog_occ = 0, m_prog_quad_late = 0;
	unsigned m_depth_next[3] = {1, 1, 1};
	std::vector<GpuQuad> m_occ;

	struct V4 { float x, y, z, w; };
	// the state both quad passes share; returns Params.pa
	V4 quad_begin(int page)
	{
		bind_page(page);
		glBindVertexArray(m_vao_quad);
		glBindBuffer(GL_ARRAY_BUFFER, m_vbo_inst);
		// Only what the monitor shows is shaded. The game's 2D scenes are made of quads far larger than the picture (the masks
		// around the next track's logo reach from -456 to 967), and on a wide page with 512 rows every one of them was shaded
		// across the margins and the 112 rows below the picture as well: twice the work for parts no one sees, in exactly the
		// scenes that took longer than a refresh at 8x. While the 4:3 picture is shown (set_pillarbox) the margins are left
		// out; the page remembers that, and a page drawn this way is shown as 4:3 whatever is asked at that moment.
		const bool crop = m_pillar && m_opt.keep_aspect && m_opt.wide_margin > kCropSlack;
		const int cx = crop ? (m_opt.wide_margin - kCropSlack) * m_opt.scale : 0;
		const int ch = std::min(512, m_vis_rows + kCropSlack) * m_opt.scale;
		m_page_cropped[pidx(page)] = crop;
		glEnable(GL_SCISSOR_TEST);
		glScissor(cx, 0, page_w() - 2 * cx, ch);
		glEnable(GL_DEPTH_TEST);
		return {m_opt.filter_textures ? 1.0f : 0.0f, page_w_px(), m_opt.scale > 1 ? 1.0f : 0.0f, 0};
	}

	void quad_end()
	{
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_SCISSOR_TEST);
	}

	// the next `count` places in the page's drawing order
	unsigned depth_take(int p, int count)
	{
		if (m_depth_next[p] + unsigned(count) >= kDepthSteps)
		{
			glDisable(GL_SCISSOR_TEST);
			glClearDepth(0.0);
			glClear(GL_DEPTH_BUFFER_BIT);
			glEnable(GL_SCISSOR_TEST);
			m_depth_next[p] = 1;
		}
		const unsigned base = m_depth_next[p];
		m_depth_next[p] += unsigned(count);
		return base;
	}

	void occlude(int page, const GpuQuad *q, int count) override
	{
		CallPhase ph("occluders", page, (long long)count * (long long)sizeof(GpuQuad));
		GpuScope gq(*this, GpuPolygons);
		if (count <= 0) return;
		const V4 pa = quad_begin(page);
		// What a later quad hides is not shaded. The game paints back to front: the whole race scene and then, when the next
		// track opens, four black triangles over all of it; a cleared page, the masks and the logo before that; in a race
		// the far scenery and then the ground and the road over it. Every quad has its place in the drawing order as depth
		// (counted on from batch to batch, so that what comes later lies above what is on the page). First the large opaque
		// quads - no texture or one without transparent texels, not dithered - write their place into the depth buffer, for
		// the part they cover for certain. Then all quads are painted in the game's order, and a pixel passes only where no
		// such quad with a later place lies: the picture is the same, the hidden pixels are never shaded.
		// (The quads arrive here before they are drawn, all of a picture at once: the masks come last, after the scene, the
		// shadows and the cars, which are separate draw calls.)
		const int p = pidx(page);
		const unsigned base = depth_take(p, count);
		m_occ_base[p] = base;
		m_occ_left[p] = count;
		m_occ.clear();
		for (int i = 0; i < count; i++)
		{
			const uint32_t f = q[i].flags;
			if ((f & 0x2000) || ((f & 0x300) == 0x100 && (f & 0x800))) continue;   // dithered, or a texture with transparent texels
			const float *v = q[i].p;
			const float w = std::max(std::max(v[0], v[2]), std::max(v[4], v[6])) - std::min(std::min(v[0], v[2]), std::min(v[4], v[6]));
			const float h = std::max(std::max(v[1], v[3]), std::max(v[5], v[7])) - std::min(std::min(v[1], v[3]), std::min(v[5], v[7]));
			if (w * h < kOccluderArea) continue;
			m_occ.push_back(q[i]);
			m_occ.back().edge = base + unsigned(i);
		}
		if (!m_occ.empty())
		{
			glUseProgram(m_prog_occ);
			glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
			glDepthFunc(GL_GREATER);
			set_params(pa, {0, kDepthStep, -1.0f, 1.0f});
			for (size_t done = 0; done < m_occ.size();)
			{
				const size_t n = std::min(m_occ.size() - done, size_t(MAX_BATCH));
				glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), m_occ.data() + done, GL_DYNAMIC_DRAW);
				glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(n));
				done += n;
			}
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		}
		quad_end();
	}

	void draw(int page, const GpuQuad *q, int count) override
	{
		CallPhase ph("polygons", page, (long long)count * (long long)sizeof(GpuQuad));
		GpuScope gq(*this, GpuPolygons);
		if (count <= 0) return;
		const V4 pa = quad_begin(page);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_ram);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_pal);
		glActiveTexture(GL_TEXTURE0 + 2);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);
		glActiveTexture(GL_TEXTURE0 + 4);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_ref);
		glActiveTexture(GL_TEXTURE0);
		// the quads' places in the order: as announced (occlude), or the next ones
		const int p = pidx(page);
		unsigned base;
		if (m_occ_left[p] >= count) { base = m_occ_base[p]; m_occ_base[p] += unsigned(count); m_occ_left[p] -= count; }
		else { m_occ_left[p] = 0; base = depth_take(p, count); }
		glUseProgram(m_prog_quad);
		glDepthFunc(GL_GEQUAL);
		glDepthMask(GL_FALSE);
		for (int done = 0; done < count;)
		{
			// (A run of pictures with a checkerboard of their own - bit 16 of the texture base, MidVUnit::gpu_add_quad - is
			// blended: the shader gives the board half strength. Everything else as before, without.)
			const bool blend = (q[done].texbase & 0x10000u) != 0;
			int n = 1;
			while (done + n < count && n < MAX_BATCH && ((q[done + n].texbase & 0x10000u) != 0) == blend) n++;
			if (blend) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
			// (half a step above the quad's own place: its own entry in the depth buffer must not hide it)
			set_params(pa, {float(base + unsigned(done)) + 0.5f, kDepthStep, -1.0f, 0});
			glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), q + done, GL_DYNAMIC_DRAW);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, n);
			if (blend) glDisable(GL_BLEND);
			done += n;
		}
		glDepthMask(GL_TRUE);
		quad_end();
	}

	void draw_over(int page, const GpuQuad *q, int count) override
	{
		// (draw() takes fresh places, later than all on the page, when none are announced)
		const int p = pidx(page);
		const int left = m_occ_left[p];
		const unsigned base = m_occ_base[p];
		m_occ_left[p] = 0;
		draw(page, q, count);
		m_occ_left[p] = left;
		m_occ_base[p] = base;
	}

	void draw_where(int page, const GpuQuad *mask, int mask_count, const GpuQuad *cover, int cover_count, const GpuQuad *q, int count) override
	{
		CallPhase ph("polygons under", page, (long long)(count + mask_count + cover_count) * (long long)sizeof(GpuQuad));
		GpuScope gq(*this, GpuPolygons);
		if (count <= 0 || mask_count <= 0) return;
		const V4 pa = quad_begin(page);
		// The depth buffer holds places in the drawing order (occlude); what is on the page has places before `base`.
		//   1. the mask writes the last of the places taken here, over its whole outline (the quads' own vertex path with
		//      a step of 0: every quad at the same depth);
		//   2. the cover writes the first of them, whatever is stored, a little inside its outline (the occluders' path);
		//   3. the quads have the places in between and pass where the stored place is not EARLIER than theirs: under
		//      the mask where no cover is, and nowhere else.
		// What is painted afterwards has later places and is not kept out by any of this.
		const int p = pidx(page);
		m_occ_left[p] = 0;
		const unsigned base = depth_take(p, count + 3), top = base + unsigned(count) + 2;
		auto depth_only = [&](const GpuQuad *v, size_t total) {
			for (size_t done = 0; done < total;)
			{
				const size_t n = std::min(total - done, size_t(MAX_BATCH));
				glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), v + done, GL_DYNAMIC_DRAW);
				glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(n));
				done += n;
			}
		};
		glUseProgram(m_prog_occ);
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glDepthFunc(GL_GREATER);
		set_params(pa, {0, 0, float(top) * kDepthStep - 1.0f, 0});
		depth_only(mask, size_t(mask_count));
		if (cover_count > 0)
		{
			m_occ.assign(cover, cover + cover_count);
			for (GpuQuad &m : m_occ) m.edge = base;
			glDepthFunc(GL_ALWAYS);
			set_params(pa, {0, kDepthStep, -1.0f, 1.0f});
			depth_only(m_occ.data(), m_occ.size());
		}
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_ram);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_pal);
		glActiveTexture(GL_TEXTURE0 + 2);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);
		glActiveTexture(GL_TEXTURE0 + 4);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_ref);
		glActiveTexture(GL_TEXTURE0);
		glUseProgram(m_prog_quad);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_FALSE);
		for (int done = 0; done < count;)
		{
			int n = std::min(count - done, MAX_BATCH);
			set_params(pa, {float(base + 1u + unsigned(done)) + 0.5f, kDepthStep, -1.0f, 0});
			glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), q + done, GL_DYNAMIC_DRAW);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, n);
			done += n;
		}
		glDepthMask(GL_TRUE);
		quad_end();
	}

	void draw_depth(int page, const GpuQuad *q, int count, const GpuQuad *occ, int occ_count, bool own_depth, int announced) override
	{
		CallPhase ph("depth quads", page, (long long)(count + occ_count) * (long long)sizeof(GpuQuad));
		GpuScope gq(*this, GpuPolygons);
		if (count <= 0) return;
		// (quads that were announced, see occlude: their places in the order are passed over)
		if (const int p = pidx(page); announced > 0 && m_occ_left[p] >= announced) { m_occ_base[p] += unsigned(announced); m_occ_left[p] -= announced; }
		const V4 pa = quad_begin(page);
		// The page's depth buffer holds places in the drawing order (occlude). For the object's own depth it is emptied
		// in the object's rectangle, used, and emptied again: what was known there about later quads is lost, which costs
		// some shading and changes no pixel (the order of painting is what decides).
		float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
		for (int i = 0; i < count; i++)
			for (int k = 0; k < 4; k++)
			{
				minx = std::min(minx, q[i].p[k * 2]); maxx = std::max(maxx, q[i].p[k * 2]);
				miny = std::min(miny, q[i].p[k * 2 + 1]); maxy = std::max(maxy, q[i].p[k * 2 + 1]);
			}
		const bool crop = m_page_cropped[pidx(page)];
		const int cx = crop ? (m_opt.wide_margin - kCropSlack) * m_opt.scale : 0;
		const int ch = std::min(512, m_vis_rows + kCropSlack) * m_opt.scale;
		const int x0 = std::max(cx, int(std::floor(minx - 2)) * m_opt.scale), x1 = std::min(page_w() - cx, int(std::ceil(maxx + 2)) * m_opt.scale);
		const int y0 = std::max(0, int(std::floor(miny - 2)) * m_opt.scale), y1 = std::min(ch, int(std::ceil(maxy + 2)) * m_opt.scale);
		if (x1 <= x0 || y1 <= y0) { quad_end(); return; }
		glScissor(x0, y0, x1 - x0, y1 - y0);
		glClearDepth(0.0);
		glDepthMask(GL_TRUE);
		glClear(GL_DEPTH_BUFFER_BIT);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_ram);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_pal);
		glActiveTexture(GL_TEXTURE0 + 2);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);
		glActiveTexture(GL_TEXTURE0 + 4);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_ref);
		glActiveTexture(GL_TEXTURE0);
		glUseProgram(m_prog_quad_late);
		glDepthFunc(GL_GEQUAL);
		glEnable(GL_DEPTH_CLAMP);
		set_params(pa, {0, 2.0f, -1.0f, 2.0f});
		// What lies in front of the object writes its depth and nothing else (a see-through texel does not: a fence
		// hides what its bars hide); the object then passes where it is nearer.
		if (occ_count > 0)
		{
			glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
			for (int done = 0; done < occ_count;)
			{
				int n = std::min(occ_count - done, MAX_BATCH);
				glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), occ + done, GL_DYNAMIC_DRAW);
				glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, n);
				done += n;
			}
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		}
		if (!own_depth) glDepthMask(GL_FALSE);
		for (int done = 0; done < count;)
		{
			int n = std::min(count - done, MAX_BATCH);
			glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), q + done, GL_DYNAMIC_DRAW);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, n);
			done += n;
		}
		glDepthMask(GL_TRUE);
		glDisable(GL_DEPTH_CLAMP);
		glClear(GL_DEPTH_BUFFER_BIT);
		quad_end();
	}

	void draw_shadows(int page, const GpuQuad *q, int count) override
	{
		CallPhase ph("shadows", page, (long long)count * (long long)sizeof(GpuQuad));
		GpuScope gq(*this, GpuShadows);
		if (count <= 0 || shadows_empty(q, count)) return;
		// An announced batch (shadows_ahead): its masks are made together with those of the batches after it, and here it
		// only darkens the page. What follows below is a batch alone - one not announced, or one no layer was free for.
		if (const int at = m_splan.find(q, count); at >= 0)
		{
			ShadowPlan::Batch &a = m_splan.b[size_t(at)];
			if (!a.live) return;
			if (a.layer < 0) shadow_round(at);
			a.live = false;
			if (a.layer >= 0)
			{
				bind_page(page);
				glEnable(GL_SCISSOR_TEST);
				glScissor(a.rp[0], a.rp[1], a.rp[2] - a.rp[0], a.rp[3] - a.rp[1]);
				glEnable(GL_BLEND);
				glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				glUseProgram(m_prog_scomp);
				glActiveTexture(GL_TEXTURE0);
				glBindTexture(GL_TEXTURE_2D, m_maskl_tex[a.layer][1]);
				set_params({-1, -1, 1, 1}, {0, 0, 1, 1}, {m_opt.shadow_strength, 0, 0, 0});
				glBindVertexArray(m_vao_empty);
				glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
				glDisable(GL_BLEND);
				glDisable(GL_SCISSOR_TEST);
				return;
			}
		}
		// Soft shadows in three small steps instead of one large one. Before, every pixel of the batch's rectangle on the page
		// read the mask 49 times: at 6x and with a few cars near the camera that alone took longer than a display refresh
		// (15-20 ms on the GPU, the cause of the hitches in traffic). Now the mask is drawn at no more than twice the arcade
		// resolution (a soft shadow has no finer detail), blurred there into a second mask, and the page reads that one once
		// per pixel. Each step only touches the batch's rectangle; the first reaches a radius further than the second, so
		// that the blur never reads what an earlier shadow left in the mask.
		const int sz = page_h(), pw = page_w();
		const int ms = mask_scale(m_opt), mw = mask_w(), mh = mask_h();
		const float sc = float(m_opt.scale), radius = std::max(0.5f, m_opt.shadow_soft);   // in arcade pixels
		float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
		for (int i = 0; i < count; i++)
			for (int k = 0; k < 4; k++)
			{
				minx = std::min(minx, q[i].p[k * 2]); maxx = std::max(maxx, q[i].p[k * 2]);
				miny = std::min(miny, q[i].p[k * 2 + 1]); maxy = std::max(maxy, q[i].p[k * 2 + 1]);
			}
		// the batch's rectangle in arcade pixels, grown by `g` radii, in pixels of a target that is `k` times the arcade size
		auto rect = [&](float g, float k, int w, int h, int r[4]) {
			r[0] = std::clamp(int(std::floor((minx - radius * g - 1) * k)), 0, w); r[2] = std::clamp(int(std::ceil((maxx + radius * g + 1) * k)), 0, w);
			r[1] = std::clamp(int(std::floor((miny - radius * g - 1) * k)), 0, h); r[3] = std::clamp(int(std::ceil((maxy + radius * g + 1) * k)), 0, h);
			return r[2] > r[0] && r[3] > r[1];
		};
		int rm[4], rb[4], rp[4];
		if (!rect(2, float(ms), mw, mh, rm) || !rect(1, float(ms), mw, mh, rb) || !rect(1, sc, pw, sz, rp)) return;
		// The page's rectangle stays inside what the blur writes: rounded for itself it could reach a pixel further, and that
		// pixel read what an earlier shadow had left in the second mask (a faint line at the rectangle's edge; with the
		// pictures in between the earlier shadow is the same car's, half a step away).
		const int lim[4] = {0, 0, mw, mh};
		for (int k = 0; k < 2; k++)
		{
			if (rb[k] > lim[k]) rp[k] = std::max(rp[k], int(std::ceil((float(rb[k]) + 0.5f) * sc / float(ms) - 0.5f)));
			if (rb[k + 2] < lim[k + 2]) rp[k + 2] = std::min(rp[k + 2], int(std::floor((float(rb[k + 2]) - 0.5f) * sc / float(ms) - 0.5f)) + 1);
		}
		if (rp[2] <= rp[0] || rp[3] <= rp[1]) return;

		// 1. hard coverage of the shadow quads into the mask
		glBindFramebuffer(GL_FRAMEBUFFER, m_mask_fbo);
		glViewport(0, 0, mw, mh);
		glEnable(GL_SCISSOR_TEST);
		glScissor(rm[0], rm[1], rm[2] - rm[0], rm[3] - rm[1]);
		glClearColor(0, 0, 0, 0);
		glClear(GL_COLOR_BUFFER_BIT);
		glUseProgram(m_prog_smask);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_ram);
		set_params({0, page_w_px(), 0, 0}, {0, 0, 0, 0});
		glBindVertexArray(m_vao_quad);
		glBindBuffer(GL_ARRAY_BUFFER, m_vbo_inst);
		for (int done = 0; done < count;)
		{
			int n = std::min(count - done, MAX_BATCH);
			glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), q + done, GL_DYNAMIC_DRAW);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, n);
			done += n;
		}

		// 2. blurred into the second mask
		glBindFramebuffer(GL_FRAMEBUFFER, m_mask2_fbo);
		glScissor(rb[0], rb[1], rb[2] - rb[0], rb[3] - rb[1]);
		glUseProgram(m_prog_sblur);
		glBindTexture(GL_TEXTURE_2D, m_mask_tex);
		set_params({-1, -1, 1, 1}, {0, 0, 1, 1}, {0, radius * float(ms), 1.0f / float(mw), 1.0f / float(mh)});
		glBindVertexArray(m_vao_empty);
		glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);

		// 3. the blurred mask darkens the page
		bind_page(page);
		glScissor(rp[0], rp[1], rp[2] - rp[0], rp[3] - rp[1]);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glUseProgram(m_prog_scomp);
		glBindTexture(GL_TEXTURE_2D, m_mask2_tex);
		set_params({-1, -1, 1, 1}, {0, 0, 1, 1}, {m_opt.shadow_strength, 0, 0, 0});
		glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
		glDisable(GL_BLEND);
		glDisable(GL_SCISSOR_TEST);
	}

	void shadows_ahead(int page, const GpuQuad *quads, const std::pair<int, int> *runs, int n) override
	{
		(void)page;
		m_splan.set(quads, runs, n, std::max(0.5f, m_opt.shadow_soft), mask_scale(m_opt), mask_w(), mask_h(), float(m_opt.scale), page_w(), page_h());
	}

	// The masks of batch `first` and of the later announced batches that find a layer (ShadowPlan): a layer's mask takes
	// the quads of all its batches, then each of them is blurred into the layer's second mask - the same two steps as
	// for a batch alone, see draw_shadows.
	void shadow_round(int first)
	{
		m_splan.round(first, mask_scale(m_opt) <= 2 ? kShadowLayers : 0, size_t(1) << 20, m_spick);
		if (m_spick.empty()) return;
		const int ms = mask_scale(m_opt), mw = mask_w(), mh = mask_h();
		const float radius = std::max(0.5f, m_opt.shadow_soft);
		glViewport(0, 0, mw, mh);
		glEnable(GL_SCISSOR_TEST);
		glClearColor(0, 0, 0, 0);
		glActiveTexture(GL_TEXTURE0);
		glBindBuffer(GL_ARRAY_BUFFER, m_vbo_inst);
		for (int l = 0; l < kShadowLayers; l++)
		{
			// (the layer's quads, and the rectangle its mask is cleared in: all of its batches' `rm`)
			m_sround_q.clear();
			int u[4] = {0, 0, 0, 0};
			for (int i : m_spick)
			{
				const ShadowPlan::Batch &a = m_splan.b[size_t(i)];
				if (a.layer != l) continue;
				if (m_sround_q.empty()) for (int k = 0; k < 4; k++) u[k] = a.rm[k];
				else { u[0] = std::min(u[0], a.rm[0]); u[1] = std::min(u[1], a.rm[1]); u[2] = std::max(u[2], a.rm[2]); u[3] = std::max(u[3], a.rm[3]); }
				m_sround_q.insert(m_sround_q.end(), a.q, a.q + a.count);
			}
			if (m_sround_q.empty()) continue;
			glBindFramebuffer(GL_FRAMEBUFFER, m_maskl_fbo[l][0]);
			glScissor(u[0], u[1], u[2] - u[0], u[3] - u[1]);
			glClear(GL_COLOR_BUFFER_BIT);
			glUseProgram(m_prog_smask);
			glBindTexture(GL_TEXTURE_2D, m_tex_ram);
			set_params({0, page_w_px(), 0, 0}, {0, 0, 0, 0});
			glBindVertexArray(m_vao_quad);
			const int count = int(m_sround_q.size());
			for (int done = 0; done < count;)
			{
				int n = std::min(count - done, MAX_BATCH);
				glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(n) * sizeof(GpuQuad), m_sround_q.data() + done, GL_DYNAMIC_DRAW);
				glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, n);
				done += n;
			}
			glBindFramebuffer(GL_FRAMEBUFFER, m_maskl_fbo[l][1]);
			glUseProgram(m_prog_sblur);
			glBindTexture(GL_TEXTURE_2D, m_maskl_tex[l][0]);
			set_params({-1, -1, 1, 1}, {0, 0, 1, 1}, {0, radius * float(ms), 1.0f / float(mw), 1.0f / float(mh)});
			glBindVertexArray(m_vao_empty);
			for (int i : m_spick)
			{
				const ShadowPlan::Batch &a = m_splan.b[size_t(i)];
				if (a.layer != l) continue;
				glScissor(a.rb[0], a.rb[1], a.rb[2] - a.rb[0], a.rb[3] - a.rb[1]);
				glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
			}
		}
		glDisable(GL_SCISSOR_TEST);
	}

	void latch(int page, int visible_rows) override
	{
		CallPhase ph("latch", page);
		GpuScope gq(*this, GpuLatch);
		m_vis_rows = std::clamp(visible_rows, 1, 512);
		int rows = m_vis_rows * m_opt.scale;
		// a page whose margins were not drawn (see draw) is copied without them
		m_disp_cropped = m_page_cropped[pidx(page)];
		const int cx = m_disp_cropped ? (m_opt.wide_margin - kCropSlack) * m_opt.scale : 0;
		glCopyImageSubData(m_page_tex[pidx(page)], GL_TEXTURE_2D, 0, cx, 0, 0, m_disp_tex, GL_TEXTURE_2D, 0, cx, 0, 0, page_w() - 2 * cx, rows, 1);
	}

	void copy_page(int from, int to) override
	{
		if (pages() < 3 && (from > 1 || to > 1)) return;
		CallPhase ph("copy page", to);
		GpuScope gq(*this, GpuLatch);
		m_page_cropped[pidx(to)] = m_page_cropped[pidx(from)];
		glCopyImageSubData(m_page_tex[pidx(from)], GL_TEXTURE_2D, 0, 0, 0, 0, m_page_tex[pidx(to)], GL_TEXTURE_2D, 0, 0, 0, 0, page_w(), page_h(), 1);
	}

	void restore_overlay(const uint16_t *layer) override
	{
		CallPhase ph("overlay", 0, 512 * 1024);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_ovl);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 512, GL_RED_INTEGER, GL_UNSIGNED_SHORT, layer);
	}

	void present(int vis_w, int vis_h) override
	{
		CallPhase ph("present");
		q_begin(GpuPresent);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, m_win_w, m_win_h);
		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT);

		// letterbox rect in pixels
		float dw = float(m_win_w), dh = float(m_win_h);
		float tw = dw, th = dh;
		const bool pillar = (m_pillar || m_disp_cropped) && m_opt.wide_margin > 0 && m_opt.keep_aspect;
		if (m_opt.keep_aspect)
		{
			float a = pillar ? 4.0f / 3.0f : m_opt.aspect;
			if (dw / dh > a) { th = dh; tw = dh * a; } else { tw = dw; th = dw / a; }
			if (m_opt.integer_scale)
			{
				float k = std::max(1.0f, std::floor(th / float(vis_h)));
				th = k * vis_h; tw = th * a;
				if (tw > dw) { tw = dw; th = tw / a; }
			}
		}
		float x0 = (dw - tw) * 0.5f, y0 = (dh - th) * 0.5f;
		if (m_bezel_tex && m_opt.keep_aspect)
		{
			// the bezel: its screen on the rectangle of the picture's shape (the 4:3 picture of a menu lies inside it), drawn
			// with the present pass as it is (look 0: the averaging when it is made smaller, nothing else)
			float bw = dw, bh = dh, r[4];
			const float a = m_opt.aspect;
			if (dw / dh > a) { bh = dh; bw = dh * a; } else { bw = dw; bh = dw / a; }
			if (m_opt.integer_scale) { bh = th; bw = bh * a; }
			bezel_place(m_bezel, (dw - bw) * 0.5f, (dh - bh) * 0.5f, bw, bh, r);
			set_params({r[0] / dw * 2 - 1, 1 - r[1] / dh * 2, r[2] / dw * 2 - 1, 1 - r[3] / dh * 2}, {0, 0, 1, 1}, {0, 0, 0, 0});
			glUseProgram(m_prog_present);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, m_bezel_tex);
			glBindVertexArray(m_vao_empty);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
		}
		// GL NDC: +y is up; image row 0 (top) must appear at the top
		Params p{};
		float nx0 = x0 / dw * 2 - 1, nx1 = (x0 + tw) / dw * 2 - 1;
		float ny_top = 1 - y0 / dh * 2, ny_bot = 1 - (y0 + th) / dh * 2;
		const float u0 = pillar ? float(m_opt.wide_margin) / page_w_px() : 0.0f, u1 = float(vis_w + (pillar ? 1 : 2) * m_opt.wide_margin) / page_w_px();
		set_params({nx0, ny_top, nx1, ny_bot}, {u0, 0, u1, float(vis_h) / 512.0f}, {0, float(m_opt.look), m_opt.look_strength, 0});
		(void)p;

		glUseProgram(m_prog_present);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_disp_tex);
		glBindVertexArray(m_vao_empty);
		// (experiment 64: the same pass a number of times more, to hold the GPU's load up: for measuring only)
		if (m_debug & 64) for (int k = m_debug >> 8; k > 0; k--) glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
		glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
		q_end();
		if (m_overlay) { CallPhase po("overlay"); m_overlay(); }
		if (m_prof && ((m_ts_head + 1) % kTs) != m_ts_tail)
		{
			// the moment the GPU has finished this frame's last call
			TsQuery &t = m_ts[m_ts_head];
			if (!t.id) glGenQueries(1, &t.id);
			t.frame = m_q_frame;
			glQueryCounter(t.id, 0x8E28);
			m_ts_head = (m_ts_head + 1) % kTs;
		}
		if (m_opt.frame_ahead_limit || (m_debug & 4))
		{
			// The frame before this one has to be finished by the GPU before this one is swapped. Without that the driver runs
			// its own thread up to four frames behind the game (measured, NVIDIA: the GPU finished a frame 63 ms after its swap
			// was called; from reading the inputs to the picture on the display it took 80 ms). The swap call then returns at
			// times that have little to do with the display, and at 8x the GPU's work ended right on the vblank every few
			// seconds: 2 % of the pictures were shown a refresh early or late. With the limit: 46 ms, and the work ends 6 ms
			// or more before its vblank. (docs/PERFORMANCE.md; [video] frame_ahead_limit = false or --gl-debug 128 turn it off.)
			if (!(m_debug & 128))
			{
				if (m_fence) { glClientWaitSync(m_fence, 1 /* GL_SYNC_FLUSH_COMMANDS_BIT */, 100000000ull); glDeleteSync(m_fence); }
				m_fence = glFenceSync(0x9117 /* GL_SYNC_GPU_COMMANDS_COMPLETE */, 0);
			}
		}
		if (m_debug & 1) glFinish();   // (test: the GPU's queued work is waited for here, so that the swap's own wait stands alone)
		if (m_debug & 2) glFlush();
		if (!m_prof) { SwapBuffers(m_dc); g_calltrace.frame++; return; }

		q_harvest();
		LARGE_INTEGER f, t0, t1;
		QueryPerformanceFrequency(&f);
		QueryPerformanceCounter(&t0);
		SwapBuffers(m_dc);
		QueryPerformanceCounter(&t1);
		m_swap_ms = double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(f.QuadPart);
		m_swap_t0 = double(t0.QuadPart) * 1000.0 / double(f.QuadPart); m_swap_t1 = double(t1.QuadPart) * 1000.0 / double(f.QuadPart);
		g_calltrace.frame++;
		m_q_frame++;
	}

	// Profiling: GPU time by render phase. A timer query around each phase's calls measures what the GPU spends on them. (One
	// query from swap to swap, as before, also counts the time the GPU waits for the CPU to hand over the next call: it read
	// 10 ms per picture at 1x, where the GPU has next to nothing to do.) Results are read when they are available, never
	// waited for; a frame's sums are published when the first result of a later frame arrives.
	enum { kPool = 512 };
	struct GpuQuery { GLuint id = 0; uint8_t phase = 0; uint32_t frame = 0; };
	GpuQuery m_pool[kPool];
	int m_qh = 0, m_qt = 0;
	uint32_t m_q_frame = 0, m_acc_frame = 0;
	double m_acc[kGpuPhases] = {}, m_last[kGpuPhases] = {-1, -1, -1, -1, -1, -1};
	void q_begin(int phase)
	{
		if (!m_prof || m_q_open || ((m_qh + 1) % kPool) == m_qt) return;
		GpuQuery &q = m_pool[m_qh];
		if (!q.id) glGenQueries(1, &q.id);
		q.phase = uint8_t(phase); q.frame = m_q_frame;
		glBeginQuery(0x88BF, q.id);
		m_q_open = true;
	}
	void q_end()
	{
		if (!m_q_open) return;
		glEndQuery(0x88BF);
		m_q_open = false;
		m_qh = (m_qh + 1) % kPool;
	}
	void q_harvest()
	{
		while (m_qt != m_qh)
		{
			GpuQuery &q = m_pool[m_qt];
			GLint ready = 0;
			glGetQueryObjectiv(q.id, 0x8867, &ready);
			if (!ready) break;
			unsigned long long ns = 0;
			glGetQueryObjectui64v(q.id, 0x8866, &ns);
			if (q.frame != m_acc_frame)
			{
				m_gpu_ms = 0;
				PhaseRec pr; pr.frame = m_acc_frame;
				for (int i = 0; i < kGpuPhases; i++) { m_last[i] = m_acc[i]; pr.ms[i] = m_acc[i]; m_gpu_ms += m_acc[i]; m_acc[i] = 0; }
				if (m_phase_done.size() < 256) m_phase_done.push_back(pr);
				m_acc_frame = q.frame;
			}
			m_acc[q.phase] += double(ns) / 1e6;
			m_qt = (m_qt + 1) % kPool;
		}
		while (m_ts_tail != m_ts_head)
		{
			TsQuery &t = m_ts[m_ts_tail];
			GLint ready = 0;
			glGetQueryObjectiv(t.id, 0x8867, &ready);
			if (!ready) break;
			unsigned long long ns = 0;
			glGetQueryObjectui64v(t.id, 0x8866, &ns);
			m_done.push_back({t.frame, double((long long)ns - m_ts_gl0) / 1e6 + m_ts_qpc0});
			m_ts_tail = (m_ts_tail + 1) % kTs;
		}
	}
	// timestamps: the GL clock is tied to the performance counter once, when profiling starts
	enum { kTs = 64 };
	struct TsQuery { GLuint id = 0; uint32_t frame = 0; };
	TsQuery m_ts[kTs];
	int m_ts_head = 0, m_ts_tail = 0;
	long long m_ts_gl0 = 0;
	double m_ts_qpc0 = 0, m_swap_t0 = 0, m_swap_t1 = 0;
	std::vector<std::pair<uint32_t, double>> m_done;
	struct PhaseRec { uint32_t frame = 0; double ms[kGpuPhases] = {}; };
	std::vector<PhaseRec> m_phase_done;
	bool pop_gpu_phases(uint32_t &idx, double ms[kGpuPhases]) override
	{
		if (m_phase_done.empty()) return false;
		idx = m_phase_done.front().frame;
		for (int i = 0; i < kGpuPhases; i++) ms[i] = m_phase_done.front().ms[i];
		m_phase_done.erase(m_phase_done.begin());
		return true;
	}
	uint32_t present_index() const override { return m_q_frame; }
	void swap_times(double &b, double &e) const override { b = m_swap_t0; e = m_swap_t1; }
	bool pop_gpu_done(uint32_t &idx, double &ms) override
	{
		if (m_done.empty()) return false;
		idx = m_done.front().first; ms = m_done.front().second;
		m_done.erase(m_done.begin());
		return true;
	}
	struct GpuScope
	{
		GlBackend &b;
		GpuScope(GlBackend &b_, int phase) : b(b_) { b.q_begin(phase); }
		~GpuScope() { b.q_end(); }
	};
	double last_gpu_phase_ms(int phase) const override { return phase >= 0 && phase < kGpuPhases ? m_last[phase] : -1.0; }

	void set_profiling(bool on) override
	{
		m_prof = on;
		if (!on) return;
		const double a = perf_now_ms();
		glGetInteger64v(0x8E28, &m_ts_gl0);          // (waits for the GPU: once, before the first frame)
		m_ts_qpc0 = (a + perf_now_ms()) * 0.5;
	}
	void set_debug(int flags) override { m_debug = flags; }
	bool set_overlay(std::function<void()> draw) override { m_overlay = std::move(draw); return true; }
	std::function<void()> m_overlay;
	void flush() override { CallPhase ph("flush"); glFlush(); }
	int m_debug = 0;
	void *m_fence = nullptr;
	double last_swap_ms() const override { return m_swap_ms; }
	double last_gpu_ms() const override { return m_gpu_ms; }
	bool m_prof = false, m_q_open = false;
	double m_swap_ms = -1.0, m_gpu_ms = -1.0;

	bool read_display(std::vector<uint32_t> &out, int &w, int &h) override
	{
		CallPhase ph("readback");
		w = page_w(); h = page_h();
		out.resize(size_t(w) * h);
		glBindTexture(GL_TEXTURE_2D, m_disp_tex);
		glPixelStorei(GL_PACK_ALIGNMENT, 4);
		glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
		return true;
	}

	// ---- Cruis'n Exotica's Zeus 2 (video_backend.h, src/video/zeus2_gpu.cpp): its polygons on the same pages, at the
	// internal resolution, with their own depth (the hardware's z) and the Zeus 2's texturing in kZeusFrag
	bool zeus_supported() const override { return true; }

	void zeus_resources()
	{
		if (m_prog_zeus) return;
		std::string err;
		m_prog_zeus = link(shader_src::kZeusVert, shader_src::kZeusFrag, err);
		if (!m_prog_zeus) std::fprintf(stderr, "zeus shader: %s\n", err.c_str());
		new_tex(m_tex_zwave, GL_R32UI, 2048, 2048);
		new_tex(m_tex_zpal, GL_RGBA8, 256, kZeusPalRows);
		new_tex(m_tex_zblit, GL_RGBA8, 512, 512);
		glGenVertexArrays(1, &m_vao_zeus);
		glGenBuffers(1, &m_vbo_zeus);
		glBindVertexArray(m_vao_zeus);
		glBindBuffer(GL_ARRAY_BUFFER, m_vbo_zeus);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(GpuZeusVert), reinterpret_cast<const void *>(0));
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GpuZeusVert), reinterpret_cast<const void *>(16));
		glEnableVertexAttribArray(2);
		glVertexAttribIPointer(2, 4, GL_UNSIGNED_INT, sizeof(GpuZeusVert), reinterpret_cast<const void *>(24));
		glEnableVertexAttribArray(3);
		glVertexAttribIPointer(3, 4, GL_UNSIGNED_INT, sizeof(GpuZeusVert), reinterpret_cast<const void *>(40));
		glEnableVertexAttribArray(4);
		glVertexAttribIPointer(4, 2, GL_UNSIGNED_INT, sizeof(GpuZeusVert), reinterpret_cast<const void *>(56));
		glBindVertexArray(0);
	}

	void zeus_waveram(const uint32_t *wave, uint32_t first, uint32_t words) override
	{
		zeus_resources();
		if (!words) return;
		const uint32_t r0 = first >> 11, r1 = std::min<uint32_t>((first + words - 1) >> 11, 2047);
		CallPhase ph("zeus waveram", 0, (long long)(r1 - r0 + 1) * 8192);
		GpuScope gq(*this, GpuUpload);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_zwave);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, GLint(r0), 2048, GLsizei(r1 - r0 + 1), GL_RED_INTEGER, GL_UNSIGNED_INT, wave + size_t(r0) * 2048);
	}

	void zeus_palette(int row, const uint32_t *rgb) override
	{
		zeus_resources();
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_zpal);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, row, 256, 1, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, rgb);
		glActiveTexture(GL_TEXTURE0);
	}

	void zeus_draw(int page, const GpuZeusBatch &b, const GpuZeusVert *v, int count) override
	{
		zeus_resources();
		if (count <= 0 || !m_prog_zeus) return;
		CallPhase ph("zeus polygons", page, (long long)count * (long long)sizeof(GpuZeusVert));
		GpuScope gq(*this, GpuPolygons);
		bind_page(page);
		m_page_cropped[pidx(page)] = false;
		const int s = m_opt.scale;
		glEnable(GL_SCISSOR_TEST);
		glScissor(b.clip_x0 * s, b.clip_y0 * s, (b.clip_x1 - b.clip_x0 + 1) * s, (b.clip_y1 - b.clip_y0 + 1) * s);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(b.depth_test ? GL_LEQUAL : GL_ALWAYS);
		glDepthMask(b.depth_write ? GL_TRUE : GL_FALSE);
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_SRC1_COLOR);
		glUseProgram(m_prog_zeus);
		set_params({page_w_px(), 512.0f, 0, 0}, {0, 0, 0, 0});
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_zwave);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_zpal);
		glActiveTexture(GL_TEXTURE0 + 2);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);   // (Exotica's replacement pictures)
		glActiveTexture(GL_TEXTURE0);
		glBindVertexArray(m_vao_zeus);
		glBindBuffer(GL_ARRAY_BUFFER, m_vbo_zeus);
		glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(count) * sizeof(GpuZeusVert), v, GL_DYNAMIC_DRAW);
		glDrawArrays(GL_TRIANGLES, 0, count);
		glBindVertexArray(0);
		glDisable(GL_BLEND);
		glDepthMask(GL_TRUE);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_SCISSOR_TEST);
	}

	void zeus_clear(int page, int row0, int row1, uint32_t rgb, int32_t depth) override
	{
		row0 = std::clamp(row0, 0, 512); row1 = std::clamp(row1, 0, 512);
		if (row1 <= row0) return;
		CallPhase ph("zeus clear", page);
		bind_page(page);
		const int s = m_opt.scale;
		glEnable(GL_SCISSOR_TEST);
		glScissor(0, row0 * s, page_w(), (row1 - row0) * s);
		glDepthMask(GL_TRUE);
		glClearColor(float((rgb >> 16) & 255) / 255.0f, float((rgb >> 8) & 255) / 255.0f, float(rgb & 255) / 255.0f, 1.0f);
		glClearDepth(double(std::clamp(depth, 0, 0xffffff)) / 16777216.0);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glDisable(GL_SCISSOR_TEST);
	}

	void zeus_blit(int page, const uint32_t *rgb, int stride, int w, int h) override
	{
		zeus_resources();
		w = std::clamp(w, 1, 512); h = std::clamp(h, 1, 512);
		CallPhase ph("zeus blit", page);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_zblit);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, stride);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, rgb);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		bind_page(page);
		m_page_cropped[pidx(page)] = false;
		// the picture over the 4:3 part of the page, its own pixels (look 0: as it is)
		const float px = page_w_px(), m = float(m_opt.wide_margin);
		set_params({m / px * 2 - 1, -1.0f, (m + float(w)) / px * 2 - 1, float(h) / 512.0f * 2 - 1}, {0, 0, float(w) / 512.0f, float(h) / 512.0f}, {0, 0, 0, 0});
		glUseProgram(m_prog_present);
		glBindVertexArray(m_vao_empty);
		glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 1);
		glBindVertexArray(0);
	}

	// ---- California Speed's Voodoo 1 (video_backend.h, src/video/voodoo_gpu.cpp): its triangles on pages of their own (one
	// per colour buffer, one depth buffer for all as the Voodoo's aux buffer), drawn by kVoodooFrag; the blend, the depth
	// test and the write masks are the fixed-function stages'
	bool voodoo_supported() const override { return true; }

	bool voodoo_resources()
	{
		if (m_vd_ready) return m_prog_voodoo && m_prog_vblit && m_prog_vlatch;
		m_vd_ready = true;
		std::string err;
		m_prog_voodoo = link(shader_src::kVoodooVert, shader_src::kVoodooFrag, err);
		if (!m_prog_voodoo) std::fprintf(stderr, "voodoo shader: %s\n", err.c_str());
		m_prog_vblit = link(shader_src::kRectVert, shader_src::kVoodooBlitFrag, err);
		if (!m_prog_vblit) std::fprintf(stderr, "voodoo blit shader: %s\n", err.c_str());
		m_prog_vlatch = link(shader_src::kRectVert, shader_src::kVoodooLatchFrag, err);
		if (!m_prog_vlatch) std::fprintf(stderr, "voodoo latch shader: %s\n", err.c_str());
		new_tex(m_tex_vram, GL_R32UI, 1024, 4096);   // (a TMU 1024 rows, TMU 1 after TMU 0; the Voodoo 3's one memory all of it)
		new_tex(m_tex_vlut, GL_RGBA8, 256, kVoodooLutRows);
		new_tex(m_tex_vblit, GL_RGBA8, 512, 512);
		glGenBuffers(2, m_ssbo_v);
		glGenFramebuffers(1, &m_vd_disp_fbo);
		return m_prog_voodoo && m_prog_vblit && m_prog_vlatch;
	}

	// the Voodoo's page as the framebuffer (made again when the pages' size changed)
	void voodoo_bind(int page)
	{
		const int pw = page_w(), ph = page_h();
		if (m_vd_w != pw || m_vd_h != ph)
		{
			if (m_vd_depth) glDeleteTextures(1, &m_vd_depth);
			new_tex(m_vd_depth, GL_DEPTH_COMPONENT32F, pw, ph);
			for (int i = 0; i < 3; i++)
			{
				if (m_vd_tex[i]) glDeleteTextures(1, &m_vd_tex[i]);
				new_tex(m_vd_tex[i], GL_RGBA8, pw, ph);
				if (!m_vd_fbo[i]) glGenFramebuffers(1, &m_vd_fbo[i]);
				glBindFramebuffer(GL_FRAMEBUFFER, m_vd_fbo[i]);
				glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_vd_tex[i], 0);
				glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_vd_depth, 0);
				glViewport(0, 0, pw, ph);
				glClearColor(0, 0, 0, 1);
				glClearDepth(0.0);
				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			}
			m_vd_w = pw; m_vd_h = ph;
		}
		glBindFramebuffer(GL_FRAMEBUFFER, m_vd_fbo[std::clamp(page, 0, 2)]);
		glViewport(0, 0, pw, ph);
	}

	void voodoo_texram(int tmu, const uint8_t *ram, int first_row, int rows) override
	{
		if (!voodoo_resources() || rows <= 0) return;
		const int limit = (tmu & 1) ? 1024 : 4096;
		first_row = std::clamp(first_row, 0, limit);
		rows = std::min(rows, limit - first_row);
		CallPhase ph("voodoo texram", tmu, (long long)rows * 4096);
		GpuScope gq(*this, GpuUpload);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_vram);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (tmu & 1) * 1024 + first_row, 1024, rows, GL_RED_INTEGER, GL_UNSIGNED_INT, ram + size_t(first_row) * 4096);
	}

	void voodoo_lut(int row, const uint32_t *argb) override
	{
		if (!voodoo_resources()) return;
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_vlut);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, std::clamp(row, 0, kVoodooLutRows - 1), 256, 1, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, argb);
		glActiveTexture(GL_TEXTURE0);
	}

	void voodoo_draw(int page, const GpuVoodooBatch &b, const uint32_t *tris, int count, const uint32_t *tex, int tex_count) override
	{
		if (count <= 0 || !voodoo_resources()) return;
		CallPhase ph("voodoo triangles", page, (long long)count * kVoodooTriWords * 4);
		GpuScope gq(*this, GpuPolygons);
		voodoo_bind(page);
		const int s = m_opt.scale;
		glEnable(GL_SCISSOR_TEST);
		glScissor(b.clip_x0 * s, b.clip_y0 * s, (b.clip_x1 - b.clip_x0) * s, (b.clip_y1 - b.clip_y0) * s);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_NEVER + GLenum(b.depth_func & 7));
		glDepthMask(b.depth_write ? GL_TRUE : GL_FALSE);
		glColorMask(b.rgb_write, b.rgb_write, b.rgb_write, b.alpha_write);
		if (b.mix) { glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_SRC_ALPHA); }
		else glDisable(GL_BLEND);   // (the shader blends, reading the page under the pixel it writes)
		// A blended batch reads the page it draws to (u_dst): each of its pixels once, at the place it writes, as the
		// batches never hold two triangles over one pixel (VoodooGpu) - the texture barrier makes what the batches before
		// wrote visible to it. (In place of a copy of the page under the batch: at 8x the copies were most of a race's
		// drawing time.)
		if (b.blend) glTextureBarrier();
		glUseProgram(m_prog_voodoo);
		// (above 1x: the bilinear filter's full fractions, and the LOD of the finer pixels)
		set_params({page_w_px(), 512.0f, float(s), float(m_opt.wide_margin)}, {s > 1 ? 255.0f : 0.0f, std::round(256.0f * std::log2(float(s))), 0, 0});
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_vram);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_vlut);
		glActiveTexture(GL_TEXTURE0 + 2);
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);
		for (int i = 1; i < kReplSets; i++)
		{
			glActiveTexture(GL_TEXTURE0 + 6 + i);
			glBindTexture(GL_TEXTURE_2D_ARRAY, m_repl_more[i - 1].tex);   // (0 where the pack has none: never read)
		}
		glActiveTexture(GL_TEXTURE0 + 6);
		glBindTexture(GL_TEXTURE_2D, m_vd_tex[std::clamp(page, 0, 2)]);
		glActiveTexture(GL_TEXTURE0);
		static const uint32_t none[kVoodooTexWords] = {};
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ssbo_v[0]);
		glBufferData(GL_SHADER_STORAGE_BUFFER, ptrdiff_t(count) * kVoodooTriWords * 4, tris, GL_DYNAMIC_DRAW);
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, m_ssbo_v[0]);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_ssbo_v[1]);
		glBufferData(GL_SHADER_STORAGE_BUFFER, tex_count > 0 ? ptrdiff_t(tex_count) * kVoodooTexWords * 4 : ptrdiff_t(sizeof(none)), tex_count > 0 ? tex : none, GL_DYNAMIC_DRAW);
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, m_ssbo_v[1]);
		glBindVertexArray(m_vao_empty);
		glDrawArrays(GL_TRIANGLES, 0, count * 3);
		glBindVertexArray(0);
		glDisable(GL_BLEND);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glDepthMask(GL_TRUE);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_SCISSOR_TEST);
	}

	void voodoo_clear(int page, int x0, int y0, int x1, int y1, int what, uint32_t argb, uint32_t depth) override
	{
		if (!voodoo_resources()) return;
		x0 = std::max(x0, 0); y0 = std::max(y0, 0);
		if (x1 <= x0 || y1 <= y0 || !(what & 7)) return;
		CallPhase ph("voodoo clear", page);
		voodoo_bind(page);
		const int s = m_opt.scale;
		glEnable(GL_SCISSOR_TEST);
		glScissor(x0 * s, y0 * s, (x1 - x0) * s, (y1 - y0) * s);
		GLbitfield bits = 0;
		if (what & 3)
		{
			glColorMask((what & 1) != 0, (what & 1) != 0, (what & 1) != 0, (what & 2) != 0);
			glClearColor(float((argb >> 16) & 255) / 255.0f, float((argb >> 8) & 255) / 255.0f, float(argb & 255) / 255.0f, float(argb >> 24) / 255.0f);
			bits |= GL_COLOR_BUFFER_BIT;
		}
		if (what & 4)
		{
			glDepthMask(GL_TRUE);
			glClearDepth(double(depth & 0xffff) / 65536.0);
			bits |= GL_DEPTH_BUFFER_BIT;
		}
		glClear(bits);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glDisable(GL_SCISSOR_TEST);
	}

	void voodoo_blit(int page, const uint32_t *argb, int stride, int w, int h, int x) override
	{
		if (!voodoo_resources()) return;
		w = std::clamp(w, 1, 512); h = std::clamp(h, 1, 512);
		CallPhase ph("voodoo blit", page);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, m_tex_vblit);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, stride);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, argb);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		voodoo_bind(page);
		// the pixels over the 4:3 part of the page, each an arcade pixel
		const float px = page_w_px(), m = float(m_opt.wide_margin + x);
		set_params({m / px * 2 - 1, -1.0f, (m + float(w)) / px * 2 - 1, float(h) / 512.0f * 2 - 1}, {0, 0, float(w) / 512.0f, float(h) / 512.0f}, {0, 0, 0, 0});
		glUseProgram(m_prog_vblit);
		glBindVertexArray(m_vao_empty);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glBindVertexArray(0);
	}

	void voodoo_latch(int page, int visible_rows, int lut_row, int black_margin) override
	{
		if (!voodoo_resources()) return;
		CallPhase ph("voodoo latch", page);
		GpuScope gq(*this, GpuLatch);
		voodoo_bind(page);
		m_vis_rows = std::clamp(visible_rows, 1, 512);
		m_disp_cropped = false;
		const GLuint src = m_vd_tex[std::clamp(page, 0, 2)];
		const int rows = m_vis_rows * m_opt.scale;
		if (lut_row < 0)
		{
			glCopyImageSubData(src, GL_TEXTURE_2D, 0, 0, 0, 0, m_disp_tex, GL_TEXTURE_2D, 0, 0, 0, 0, page_w(), rows, 1);
			return;
		}
		// through the gamma table, pixel for pixel
		glBindFramebuffer(GL_FRAMEBUFFER, m_vd_disp_fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_disp_tex, 0);
		glViewport(0, 0, page_w(), page_h());
		const float bl = float(std::max(black_margin, 0) * m_opt.scale), br = black_margin > 0 ? float((m_opt.page_cols + black_margin) * m_opt.scale) : 1e9f;
		set_params({-1.0f, -1.0f, 1.0f, float(rows) / float(page_h()) * 2 - 1}, {0, 0, 1, 1}, {float(lut_row), bl, br, 0});
		glUseProgram(m_prog_vlatch);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, m_tex_vlut);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, src);
		glBindVertexArray(m_vao_empty);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glBindVertexArray(0);
		voodoo_bind(page);
	}

private:
	static constexpr int MAX_BATCH = 8192;
	GLuint m_prog_zeus = 0, m_vao_zeus = 0, m_vbo_zeus = 0, m_tex_zwave = 0, m_tex_zpal = 0, m_tex_zblit = 0;
	bool m_vd_ready = false;
	GLuint m_prog_voodoo = 0, m_prog_vblit = 0, m_prog_vlatch = 0, m_vd_disp_fbo = 0, m_tex_vram = 0, m_tex_vlut = 0, m_tex_vblit = 0, m_ssbo_v[2] = {0, 0};
	GLuint m_vd_tex[3] = {0, 0, 0}, m_vd_fbo[3] = {0, 0, 0}, m_vd_depth = 0;
	int m_vd_w = 0, m_vd_h = 0;

	GLuint compile(GLenum type, const char *body, std::string &err)
	{
		const char *srcs[2] = {shader_src::kCommon, body};
		GLuint s = glCreateShader(type);
		glShaderSource(s, 2, srcs, nullptr);
		glCompileShader(s);
		GLint ok = 0;
		glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
		if (!ok)
		{
			char log[2048];
			glGetShaderInfoLog(s, sizeof(log), nullptr, log);
			err = std::string("GLSL compile error: ") + log;
			return 0;
		}
		return s;
	}

	GLuint link(const char *vs, const char *fs, std::string &err)
	{
		GLuint v = compile(GL_VERTEX_SHADER, vs, err);
		if (!v) return 0;
		GLuint f = compile(GL_FRAGMENT_SHADER, fs, err);
		if (!f) return 0;
		GLuint p = glCreateProgram();
		glAttachShader(p, v);
		glAttachShader(p, f);
		glLinkProgram(p);
		GLint ok = 0;
		glGetProgramiv(p, GL_LINK_STATUS, &ok);
		if (!ok)
		{
			char log[2048];
			glGetProgramInfoLog(p, sizeof(log), nullptr, log);
			err = std::string("GLSL link error: ") + log;
			return 0;
		}
		glDeleteShader(v);
		glDeleteShader(f);
		return p;
	}

	bool build_programs(std::string &err)
	{
		m_prog_quad = link(shader_src::kQuadVert, shader_src::kQuadFrag, err);
		m_prog_occ = link(shader_src::kQuadVert, shader_src::kOccluderFrag, err);
		const std::string late = std::string("#define LATE_DEPTH\n") + shader_src::kQuadFrag;
		m_prog_quad_late = link(shader_src::kQuadVert, late.c_str(), err);
		m_prog_present = link(shader_src::kRectVert, shader_src::kPresentFrag, err);
		m_prog_ovl = link(shader_src::kRectVert, shader_src::kOverlayFrag, err);
		m_prog_smask = link(shader_src::kQuadVert, shader_src::kShadowMaskFrag, err);
		m_prog_scomp = link(shader_src::kRectVert, shader_src::kShadowCompFrag, err);
		m_prog_sblur = link(shader_src::kRectVert, shader_src::kShadowBlurFrag, err);
		return m_prog_quad && m_prog_quad_late && m_prog_occ && m_prog_present && m_prog_ovl && m_prog_smask && m_prog_scomp && m_prog_sblur;
	}

	void new_tex(GLuint &t, GLenum fmt, int w, int h)
	{
		glGenTextures(1, &t);
		glBindTexture(GL_TEXTURE_2D, t);
		glTexStorage2D(GL_TEXTURE_2D, 1, fmt, w, h);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}

	void create_resources()
	{
		new_tex(m_tex_ram, GL_R8UI, 256, 16384);
		new_tex(m_tex_pal, GL_RGBA8, 256, 128);
		new_tex(m_tex_ovl, GL_R16UI, 512, 512);
		{
			// a one-layer placeholder so that the array sampler is always backed by a texture
			glGenTextures(1, &m_tex_repl);
			glBindTexture(GL_TEXTURE_2D_ARRAY, m_tex_repl);
			glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 1, 1, 1);
			glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			for (GLuint *t : {&m_tex_ref})
			{
				glGenTextures(1, t);
				glBindTexture(GL_TEXTURE_2D_ARRAY, *t);
				glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 1, 1, 1);
				glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
				glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			}
		}

		glGenVertexArrays(1, &m_vao_empty);
		glGenVertexArrays(1, &m_vao_quad);
		glGenBuffers(1, &m_vbo_inst);
		glGenBuffers(1, &m_ubo);
		glBindVertexArray(m_vao_quad);
		glBindBuffer(GL_ARRAY_BUFFER, m_vbo_inst);
		glBufferData(GL_ARRAY_BUFFER, ptrdiff_t(MAX_BATCH) * sizeof(GpuQuad), nullptr, GL_DYNAMIC_DRAW);
		for (int i = 0; i < 4; i++)
		{
			glEnableVertexAttribArray(i);
			glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(GpuQuad), reinterpret_cast<const void *>(size_t(i) * 16));
			glVertexAttribDivisor(i, 1);
		}
		glEnableVertexAttribArray(4);
		glVertexAttribIPointer(4, 4, GL_UNSIGNED_INT, sizeof(GpuQuad), reinterpret_cast<const void *>(64));
		glVertexAttribDivisor(4, 1);
		glEnableVertexAttribArray(5);
		glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(GpuQuad), reinterpret_cast<const void *>(80));
		glVertexAttribDivisor(5, 1);
		glBindVertexArray(0);

		glBindBuffer(GL_UNIFORM_BUFFER, m_ubo);
		glBufferData(GL_UNIFORM_BUFFER, sizeof(Params), nullptr, GL_DYNAMIC_DRAW);
		glBindBufferBase(GL_UNIFORM_BUFFER, 3, m_ubo);

		create_pages();
	}

	void create_pages()
	{
		for (int i = 0; i < 3; i++)
		{
			if (m_page_tex[i]) { glDeleteTextures(1, &m_page_tex[i]); m_page_tex[i] = 0; }
			if (m_depth_tex[i]) { glDeleteTextures(1, &m_depth_tex[i]); m_depth_tex[i] = 0; }
			if (i == 0 && m_disp_tex) { glDeleteTextures(1, &m_disp_tex); m_disp_tex = 0; }
			if (m_fbo[i]) { /* FBOs are re-attached below; reuse the object */ }
		}
		int sz = page_h(), pw = page_w();
		for (int i = 0; i < pages(); i++)
		{
			new_tex(m_page_tex[i], GL_RGBA8, pw, sz);
			if (!m_fbo[i]) glGenFramebuffers(1, &m_fbo[i]);
			glBindFramebuffer(GL_FRAMEBUFFER, m_fbo[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_page_tex[i], 0);
			new_tex(m_depth_tex[i], GL_DEPTH_COMPONENT24, pw, sz);   // the quads' drawing order, see draw()
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_depth_tex[i], 0);
			glViewport(0, 0, pw, sz);
			glClearColor(0, 0, 0, 1);
			glClearDepth(0.0);
			glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			m_depth_next[i] = 1;
		}
		new_tex(m_disp_tex, GL_RGBA8, pw, sz);
		// the two shadow masks (see draw_shadows)
		// (and the pairs of masks the announced batches are prepared in, see shadow_round; none for hard shadows, whose
		// masks are as large as the page)
		m_splan.clear();
		for (int i = 0; i < 2 + 2 * kShadowLayers; i++)
		{
			GLuint &tex = i >= 2 ? m_maskl_tex[(i - 2) / 2][i & 1] : i ? m_mask2_tex : m_mask_tex, &fbo = i >= 2 ? m_maskl_fbo[(i - 2) / 2][i & 1] : i ? m_mask2_fbo : m_mask_fbo;
			if (tex) { glDeleteTextures(1, &tex); tex = 0; }
			if (i >= 2 && mask_scale(m_opt) > 2) continue;
			new_tex(tex, GL_R8, mask_w(), mask_h());
			if (!fbo) glGenFramebuffers(1, &fbo);
			glBindFramebuffer(GL_FRAMEBUFFER, fbo);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
			glViewport(0, 0, mask_w(), mask_h());
			glClearColor(0, 0, 0, 0);
			glClear(GL_COLOR_BUFFER_BIT);
			glBindTexture(GL_TEXTURE_2D, tex);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		apply_page_filter();
	}

	void apply_page_filter()
	{
		GLint f = m_opt.smooth_output ? GL_LINEAR : GL_NEAREST;
		for (int i = 0; i <= pages(); i++)
		{
			glBindTexture(GL_TEXTURE_2D, i == pages() ? m_disp_tex : m_page_tex[i]);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
		}
	}

	void bind_page(int page)
	{
		glBindFramebuffer(GL_FRAMEBUFFER, m_fbo[pidx(page)]);
		glViewport(0, 0, page_w(), page_h());
	}

	int m_ovl_off[3] = {0, 0, 0};
	GLuint m_tex_repl = 0, m_tex_ref = 0;
	int m_repl_w = 0, m_repl_h = 0, m_ref_w = 0, m_ref_h = 0, m_repl_mips = 1;
	bool m_repl_bc7 = false;
	struct Repl { GLuint tex = 0; int w = 0, h = 0, mips = 1; bool bc7 = false; };
	Repl m_repl_more[kReplSets - 1];   // the Voodoo's further arrays of replacement pictures
	// resolution of the shadow masks, as a multiple of the arcade's: a soft shadow needs no more than twice, a hard one the page's
	static int mask_scale(const VideoOptions &o) { const int sc = std::clamp(o.scale, 1, 16); return o.shadow_soft >= 1.0f ? std::min(sc, 2) : sc; }
	int mask_w() const { return (m_opt.page_cols + 2 * m_opt.wide_margin) * mask_scale(m_opt); }
	int mask_h() const { return 512 * mask_scale(m_opt); }
	int page_w() const { return (m_opt.page_cols + 2 * m_opt.wide_margin) * m_opt.scale; }
	int page_h() const { return 512 * m_opt.scale; }
	float page_w_px() const { return float(m_opt.page_cols + 2 * m_opt.wide_margin); }

	void set_params(V4 a, V4 b, V4 c = {0, 0, 0, 0})
	{
		Params p{{a.x, a.y, a.z, a.w}, {b.x, b.y, b.z, b.w}, {c.x, c.y, c.z, c.w}};
		glBindBuffer(GL_UNIFORM_BUFFER, m_ubo);
		glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(p), &p);
		glBindBufferBase(GL_UNIFORM_BUFFER, 3, m_ubo);
	}

	HWND m_hwnd = nullptr;
	HDC m_dc = nullptr;
	HGLRC m_rc = nullptr;
	PFNWGLSWAPINTERVALEXT m_swap_interval = nullptr;
	VideoOptions m_opt;
	int m_win_w = 1, m_win_h = 1;

	GLuint m_prog_quad = 0, m_prog_present = 0, m_prog_ovl = 0, m_prog_smask = 0, m_prog_scomp = 0;
	GLuint m_mask_tex = 0, m_mask_fbo = 0, m_mask2_tex = 0, m_mask2_fbo = 0, m_prog_sblur = 0;
	GLuint m_maskl_tex[kShadowLayers][2] = {}, m_maskl_fbo[kShadowLayers][2] = {};   // (mask and second mask of each layer)
	ShadowPlan m_splan;
	std::vector<int> m_spick;
	std::vector<GpuQuad> m_sround_q;
	GLuint m_vao_empty = 0, m_vao_quad = 0, m_vbo_inst = 0, m_ubo = 0;
	GLuint m_tex_ram = 0, m_tex_pal = 0, m_tex_ovl = 0;
	GLuint m_page_tex[3] = {0, 0, 0}, m_fbo[3] = {0, 0, 0}, m_disp_tex = 0;
	// pages 0 and 1 are the board's; page 2 is for the pictures in between (VideoOptions::interpolate)
	int pages() const { return m_opt.interpolate ? 3 : 2; }
	int pidx(int page) const { return page == 2 && m_opt.interpolate ? 2 : page & 1; }
};

} // namespace

std::unique_ptr<IVideoBackend> create_gl_backend() { return std::make_unique<GlBackend>(); }
