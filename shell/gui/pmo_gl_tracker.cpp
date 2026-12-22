// SPDX-License-Identifier: GPL-3.0-or-later
#include "pmo_gl_tracker.h"

#include <imgui_impl_opengl3_loader.h>

#include <atomic>

namespace pmo::gui {

namespace {

std::atomic<int> g_live{0};

struct Originals {
  PFNGLCREATESHADERPROC CreateShader = nullptr;
  PFNGLDELETESHADERPROC DeleteShader = nullptr;
  PFNGLCREATEPROGRAMPROC CreateProgram = nullptr;
  PFNGLDELETEPROGRAMPROC DeleteProgram = nullptr;
  PFNGLGENBUFFERSPROC GenBuffers = nullptr;
  PFNGLDELETEBUFFERSPROC DeleteBuffers = nullptr;
  PFNGLGENTEXTURESPROC GenTextures = nullptr;
  PFNGLDELETETEXTURESPROC DeleteTextures = nullptr;
  PFNGLGENVERTEXARRAYSPROC GenVertexArrays = nullptr;
  PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays = nullptr;
  PFNGLGENSAMPLERSPROC GenSamplers = nullptr;
  PFNGLDELETESAMPLERSPROC DeleteSamplers = nullptr;
};

Originals g_orig;

GLenum APIENTRY track_CreateShader(GLenum type) {
  const GLuint id = g_orig.CreateShader(type);
  if (id != 0) g_live.fetch_add(1, std::memory_order_relaxed);
  return id;
}

void APIENTRY track_DeleteShader(GLuint id) {
  if (id != 0) g_live.fetch_sub(1, std::memory_order_relaxed);
  g_orig.DeleteShader(id);
}

GLuint APIENTRY track_CreateProgram(void) {
  const GLuint id = g_orig.CreateProgram();
  if (id != 0) g_live.fetch_add(1, std::memory_order_relaxed);
  return id;
}

void APIENTRY track_DeleteProgram(GLuint id) {
  if (id != 0) g_live.fetch_sub(1, std::memory_order_relaxed);
  g_orig.DeleteProgram(id);
}

void APIENTRY track_GenBuffers(GLsizei n, GLuint* ids) {
  g_orig.GenBuffers(n, ids);
  if (ids != nullptr) g_live.fetch_add(n, std::memory_order_relaxed);
}

void APIENTRY track_DeleteBuffers(GLsizei n, const GLuint* ids) {
  if (ids != nullptr)
    for (GLsizei i = 0; i < n; ++i)
      if (ids[i] != 0) g_live.fetch_sub(1, std::memory_order_relaxed);
  g_orig.DeleteBuffers(n, ids);
}

void APIENTRY track_GenTextures(GLsizei n, GLuint* ids) {
  g_orig.GenTextures(n, ids);
  if (ids != nullptr) g_live.fetch_add(n, std::memory_order_relaxed);
}

void APIENTRY track_DeleteTextures(GLsizei n, const GLuint* ids) {
  if (ids != nullptr)
    for (GLsizei i = 0; i < n; ++i)
      if (ids[i] != 0) g_live.fetch_sub(1, std::memory_order_relaxed);
  g_orig.DeleteTextures(n, ids);
}

void APIENTRY track_GenVertexArrays(GLsizei n, GLuint* ids) {
  g_orig.GenVertexArrays(n, ids);
  if (ids != nullptr) g_live.fetch_add(n, std::memory_order_relaxed);
}

void APIENTRY track_DeleteVertexArrays(GLsizei n, const GLuint* ids) {
  if (ids != nullptr)
    for (GLsizei i = 0; i < n; ++i)
      if (ids[i] != 0) g_live.fetch_sub(1, std::memory_order_relaxed);
  g_orig.DeleteVertexArrays(n, ids);
}

void APIENTRY track_GenSamplers(GLsizei n, GLuint* ids) {
  g_orig.GenSamplers(n, ids);
  if (ids != nullptr) g_live.fetch_add(n, std::memory_order_relaxed);
}

void APIENTRY track_DeleteSamplers(GLsizei n, const GLuint* ids) {
  if (ids != nullptr)
    for (GLsizei i = 0; i < n; ++i)
      if (ids[i] != 0) g_live.fetch_sub(1, std::memory_order_relaxed);
  g_orig.DeleteSamplers(n, ids);
}

}

void ensure_gl_loader() {
  if (imgl3wProcs.gl.GetIntegerv == nullptr) imgl3wInit();
  if (imgl3wProcs.gl.CreateShader != nullptr) install_gl_tracker();
}

void install_gl_tracker() {
  if (imgl3wProcs.gl.CreateShader != track_CreateShader) g_orig.CreateShader = imgl3wProcs.gl.CreateShader;
  if (imgl3wProcs.gl.DeleteShader != track_DeleteShader) g_orig.DeleteShader = imgl3wProcs.gl.DeleteShader;
  if (imgl3wProcs.gl.CreateProgram != track_CreateProgram) g_orig.CreateProgram = imgl3wProcs.gl.CreateProgram;
  if (imgl3wProcs.gl.DeleteProgram != track_DeleteProgram) g_orig.DeleteProgram = imgl3wProcs.gl.DeleteProgram;
  if (imgl3wProcs.gl.GenBuffers != track_GenBuffers) g_orig.GenBuffers = imgl3wProcs.gl.GenBuffers;
  if (imgl3wProcs.gl.DeleteBuffers != track_DeleteBuffers) g_orig.DeleteBuffers = imgl3wProcs.gl.DeleteBuffers;
  if (imgl3wProcs.gl.GenTextures != track_GenTextures) g_orig.GenTextures = imgl3wProcs.gl.GenTextures;
  if (imgl3wProcs.gl.DeleteTextures != track_DeleteTextures) g_orig.DeleteTextures = imgl3wProcs.gl.DeleteTextures;
  if (imgl3wProcs.gl.GenVertexArrays != track_GenVertexArrays) g_orig.GenVertexArrays = imgl3wProcs.gl.GenVertexArrays;
  if (imgl3wProcs.gl.DeleteVertexArrays != track_DeleteVertexArrays) g_orig.DeleteVertexArrays = imgl3wProcs.gl.DeleteVertexArrays;
  if (imgl3wProcs.gl.GenSamplers != track_GenSamplers) g_orig.GenSamplers = imgl3wProcs.gl.GenSamplers;
  if (imgl3wProcs.gl.DeleteSamplers != track_DeleteSamplers) g_orig.DeleteSamplers = imgl3wProcs.gl.DeleteSamplers;
  imgl3wProcs.gl.CreateShader = track_CreateShader;
  imgl3wProcs.gl.DeleteShader = track_DeleteShader;
  imgl3wProcs.gl.CreateProgram = track_CreateProgram;
  imgl3wProcs.gl.DeleteProgram = track_DeleteProgram;
  imgl3wProcs.gl.GenBuffers = track_GenBuffers;
  imgl3wProcs.gl.DeleteBuffers = track_DeleteBuffers;
  imgl3wProcs.gl.GenTextures = track_GenTextures;
  imgl3wProcs.gl.DeleteTextures = track_DeleteTextures;
  imgl3wProcs.gl.GenVertexArrays = track_GenVertexArrays;
  imgl3wProcs.gl.DeleteVertexArrays = track_DeleteVertexArrays;
  imgl3wProcs.gl.GenSamplers = track_GenSamplers;
  imgl3wProcs.gl.DeleteSamplers = track_DeleteSamplers;
}

uint32_t live_gl_objects() {
  const int v = g_live.load(std::memory_order_relaxed);
  return v > 0 ? uint32_t(v) : 0u;
}

}
