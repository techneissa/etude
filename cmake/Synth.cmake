# The built-in piano engine. It has no SDL in it, so the unit tests link it too and render offline.

# The piano keeps its samples as the SoundFont's own 16 bits: upstream's tsf.h turns them into
# float, twice the memory. The build uses a copy of tsf.h that does that as each sample is read,
# in double so every float comes out the same, bit for bit, as upstream's.
set(etude_tsf_dir ${CMAKE_BINARY_DIR}/tsf)
file(READ ${tinysoundfont_SOURCE_DIR}/tsf.h etude_tsf_source)
string(REPLACE "\r\n" "\n" etude_tsf_source "${etude_tsf_source}")

# Replaces `old` with `new` everywhere in tsf.h; stops the build when it is not there.
function(etude_tsf_replace old new)
  string(FIND "${etude_tsf_source}" "${old}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "cmake/Synth.cmake: tsf.h no longer has: ${old}")
  endif()
  string(REPLACE "${old}" "${new}" etude_tsf_source "${etude_tsf_source}")
  set(etude_tsf_source "${etude_tsf_source}" PARENT_SCOPE)
endfunction()

etude_tsf_replace("float* fontSamples;" "tsf_s16* fontSamples;")
# Loading: the buffer (still typed float* on its way through tsf_load) holds the file's samples
# as they are. An odd last byte is skipped, not read.
etude_tsf_replace([[
	float *res, *out; const short *in;
	(void)pRawBuffer;
	*pSmplCount = chunkSmpl->size / (unsigned int)sizeof(short);
	*pFloatBuffer = (float*)TSF_MALLOC(*pSmplCount * sizeof(float));
	if (!*pFloatBuffer || !stream->read(stream->data, *pFloatBuffer, chunkSmpl->size)) return 0;
	for (res = *pFloatBuffer, out = res + *pSmplCount, in = (short*)res + *pSmplCount; out != res;)
		*(--out) = (float)(*(--in) / 32767.0);
	return 1;
]] [[
	(void)pRawBuffer;
	*pSmplCount = chunkSmpl->size / (unsigned int)sizeof(short);
	*pFloatBuffer = (float*)TSF_MALLOC(*pSmplCount * sizeof(short));
	if (!*pFloatBuffer || !stream->read(stream->data, *pFloatBuffer, *pSmplCount * (unsigned int)sizeof(short))) return 0;
	return chunkSmpl->size % sizeof(short) == 0 || stream->skip(stream->data, 1);
]])
etude_tsf_replace("res->fontSamples = floatBuffer;" "res->fontSamples = (tsf_s16*)(void*)floatBuffer;")
# Playing. Only the loader above keeps 16 bits: upstream's Ogg Vorbis one still makes floats, so
# a build with stb_vorbis stops.
etude_tsf_replace("float* input = f->fontSamples;" "const tsf_s16* input = f->fontSamples;")
etude_tsf_replace("(input[pos] * (1.0f - alpha) + input[nextPos] * alpha)"
                  "(TSF_SAMPLE(input[pos]) * (1.0f - alpha) + TSF_SAMPLE(input[nextPos]) * alpha)")
etude_tsf_replace("static void tsf_voice_render(" [[
#ifdef STB_VORBIS_INCLUDE_STB_VORBIS_H
#error "this tsf.h reads 16-bit samples, but the Ogg Vorbis loader makes floats (cmake/Synth.cmake)"
#endif
#define TSF_SAMPLE(s) ((float)((s) * (1.0 / 32767.0)))

static void tsf_voice_render(]])

# configure_file keeps the old file's time when nothing changed, so a reconfigure rebuilds nothing.
file(WRITE ${etude_tsf_dir}/tsf.h.new "${etude_tsf_source}")
configure_file(${etude_tsf_dir}/tsf.h.new ${etude_tsf_dir}/tsf.h COPYONLY)

# TinySoundFont's implementation plus the few helpers that need its internal structs.
# Third-party code: built without our warning flags.
add_library(etude_tsf STATIC ${PROJECT_SOURCE_DIR}/app/tsf_glue.cpp)
target_include_directories(etude_tsf SYSTEM PUBLIC ${etude_tsf_dir})
target_compile_features(etude_tsf PUBLIC cxx_std_20)
set_target_properties(etude_tsf PROPERTIES COMPILE_WARNING_AS_ERROR OFF)

add_library(etude_synth STATIC ${PROJECT_SOURCE_DIR}/app/piano_synth.cpp)
target_include_directories(etude_synth PUBLIC ${PROJECT_SOURCE_DIR}/app)
target_link_libraries(etude_synth PUBLIC etude::core PRIVATE etude_tsf etude_warnings)
