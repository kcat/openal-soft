#ifndef INPROGEXT_H
#define INPROGEXT_H

/* NOLINTBEGIN */
#include <cstddef>

#include "AL/al.h"
#include "AL/alc.h"
#include "AL/alext.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef AL_SOFT_map_buffer
#define AL_SOFT_map_buffer 1
typedef unsigned int ALbitfieldSOFT;
#define AL_MAP_READ_BIT_SOFT                     0x00000001
#define AL_MAP_WRITE_BIT_SOFT                    0x00000002
#define AL_MAP_PERSISTENT_BIT_SOFT               0x00000004
#define AL_PRESERVE_DATA_BIT_SOFT                0x00000008
typedef void (AL_APIENTRY*LPALBUFFERSTORAGESOFT)(ALuint buffer, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq, ALbitfieldSOFT flags) AL_API_NOEXCEPT17;
typedef void* (AL_APIENTRY*LPALMAPBUFFERSOFT)(ALuint buffer, ALsizei offset, ALsizei length, ALbitfieldSOFT access) AL_API_NOEXCEPT17;
typedef void (AL_APIENTRY*LPALUNMAPBUFFERSOFT)(ALuint buffer) AL_API_NOEXCEPT17;
typedef void (AL_APIENTRY*LPALFLUSHMAPPEDBUFFERSOFT)(ALuint buffer, ALsizei offset, ALsizei length) AL_API_NOEXCEPT17;
typedef void (AL_APIENTRY*LPALBUFFERSTORAGEDIRECTSOFT)(ALCcontext *context, ALuint buffer, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq, ALbitfieldSOFT flags) AL_API_NOEXCEPT17;
typedef void* (AL_APIENTRY*LPALMAPBUFFERDIRECTSOFT)(ALCcontext *context, ALuint buffer, ALsizei offset, ALsizei length, ALbitfieldSOFT access) AL_API_NOEXCEPT17;
typedef void (AL_APIENTRY*LPALUNMAPBUFFERDIRECTSOFT)(ALCcontext *context, ALuint buffer) AL_API_NOEXCEPT17;
typedef void (AL_APIENTRY*LPALFLUSHMAPPEDBUFFERDIRECTSOFT)(ALCcontext *context, ALuint buffer, ALsizei offset, ALsizei length) AL_API_NOEXCEPT17;
#ifdef AL_ALEXT_PROTOTYPES
AL_API void AL_APIENTRY alBufferStorageSOFT(ALuint buffer, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq, ALbitfieldSOFT flags) AL_API_NOEXCEPT;
AL_API void* AL_APIENTRY alMapBufferSOFT(ALuint buffer, ALsizei offset, ALsizei length, ALbitfieldSOFT access) AL_API_NOEXCEPT;
AL_API void AL_APIENTRY alUnmapBufferSOFT(ALuint buffer) AL_API_NOEXCEPT;
AL_API void AL_APIENTRY alFlushMappedBufferSOFT(ALuint buffer, ALsizei offset, ALsizei length) AL_API_NOEXCEPT;
void AL_APIENTRY alBufferStorageDirectSOFT(ALCcontext *context, ALuint buffer, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq, ALbitfieldSOFT flags) AL_API_NOEXCEPT;
void* AL_APIENTRY alMapBufferDirectSOFT(ALCcontext *context, ALuint buffer, ALsizei offset, ALsizei length, ALbitfieldSOFT access) AL_API_NOEXCEPT;
void AL_APIENTRY alUnmapBufferDirectSOFT(ALCcontext *context, ALuint buffer) AL_API_NOEXCEPT;
void AL_APIENTRY alFlushMappedBufferDirectSOFT(ALCcontext *context, ALuint buffer, ALsizei offset, ALsizei length) AL_API_NOEXCEPT;
#endif
#endif

#ifndef AL_SOFT_convolution_effect
#define AL_SOFT_convolution_effect
#define AL_EFFECT_CONVOLUTION_SOFT               0xA000
#define AL_CONVOLUTION_ORIENTATION_SOFT          0x100F /* same as AL_ORIENTATION */
#endif

#ifndef AL_SOFT_hold_on_disconnect
#define AL_SOFT_hold_on_disconnect
#define AL_STOP_SOURCES_ON_DISCONNECT_SOFT       0x19AB
#endif


#ifndef AL_EXT_32bit_formats
#define AL_EXT_32bit_formats
#define AL_FORMAT_MONO_I32                       0x19DB
#define AL_FORMAT_STEREO_I32                     0x19DC
#define AL_FORMAT_REAR_I32                       0x19DD
#define AL_FORMAT_REAR_FLOAT32                   0x19DE
#define AL_FORMAT_QUAD_I32                       0x19DF
#define AL_FORMAT_QUAD_FLOAT32                   0x19E0
#define AL_FORMAT_51CHN_I32                      0x19E1
#define AL_FORMAT_51CHN_FLOAT32                  0x19E2
#define AL_FORMAT_61CHN_I32                      0x19E3
#define AL_FORMAT_61CHN_FLOAT32                  0x19E4
#define AL_FORMAT_71CHN_I32                      0x19E5
#define AL_FORMAT_71CHN_FLOAT32                  0x19E6

#define AL_FORMAT_BFORMAT2D_I32                  0x19E7
#define AL_FORMAT_BFORMAT3D_I32                  0x19E8

#define AL_FORMAT_UHJ2CHN_I32_SOFT               0x19E9
#define AL_FORMAT_UHJ3CHN_I32_SOFT               0x19EA
#define AL_FORMAT_UHJ4CHN_I32_SOFT               0x19EB
#endif

#ifndef AL_SOFT_array_size_parameters
#define AL_SOFT_array_size_parameters
typedef void (AL_APIENTRY*LPALLISTENERIVZSOFT)(ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALLISTENERfVZSOFT)(ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETLISTENERIVZSOFT)(ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETLISTENERFVZSOFT)(ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALBUFFERIVZSOFT)(ALuint buffer, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALBUFFERFVZSOFT)(ALuint buffer, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBUFFERIVZSOFT)(ALuint buffer, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBUFFERFVZSOFT)(ALuint buffer, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBUFFERPTRVZSOFT)(ALuint buffer, ALenum param, ALvoid** valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEIVZSOFT)(ALuint source, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEFVZSOFT)(ALuint source, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEDVZSOFT)(ALuint source, ALenum param, ALdouble const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEI64VZSOFT)(ALuint source, ALenum param, ALint64SOFT const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEIVZSOFT)(ALuint source, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEFVZSOFT)(ALuint source, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEDVZSOFT)(ALuint source, ALenum param, ALdouble* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEI64VZSOFT)(ALuint source, ALenum param, ALint64SOFT* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBOOLEANVZSOFT)(ALenum pname, ALboolean* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETDOUBLEVZSOFT)(ALenum pname, ALdouble* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETFLOATVZSOFT)(ALenum pname, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETINTEGERVZSOFT)(ALenum pname, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETINTEGER64VZSOFT)(ALenum pname, ALint64SOFT* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETPOINTERVZSOFT)(ALenum pname, ALvoid** valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALEFFECTIVZSOFT)(ALuint effect, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALEFFECTFVZSOFT)(ALuint effect, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETEFFECTIVZSOFT)(ALuint effect, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETEFFECTFVZSOFT)(ALuint effect, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALFILTERIVZSOFT)(ALuint filter, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALFILTERFVZSOFT)(ALuint filter, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETFILTERIVZSOFT)(ALuint filter, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETFILTERFVZSOFT)(ALuint filter, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALAUXILIARYEFFECTSLOTIVZSOFT)(ALuint effectslot, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALAUXILIARYEFFECTSLOTFVZSOFT)(ALuint effectslot, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETAUXILIARYEFFECTSLOTIVZSOFT)(ALuint effectslot, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETAUXILIARYEFFECTSLOTFVZSOFT)(ALuint effectslot, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALLISTENERIVZDIRECTSOFT)(ALCcontext* context, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALLISTENERfVZDIRECTSOFT)(ALCcontext* context, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETLISTENERIVZDIRECTSOFT)(ALCcontext* context, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETLISTENERFVZDIRECTSOFT)(ALCcontext* context, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALBUFFERIVZDIRECTSOFT)(ALCcontext* context, ALuint buffer, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALBUFFERFVZDIRECTSOFT)(ALCcontext* context, ALuint buffer, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBUFFERIVZDIRECTSOFT)(ALCcontext* context, ALuint buffer, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBUFFERFVZDIRECTSOFT)(ALCcontext* context, ALuint buffer, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBUFFERPTRVZDIRECTSOFT)(ALCcontext* context, ALuint buffer, ALenum param, ALvoid** valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEIVZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEFVZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEDVZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALdouble const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALSOURCEI64VZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALint64SOFT const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEIVZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEFVZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEDVZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALdouble* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETSOURCEI64VZDIRECTSOFT)(ALCcontext* context, ALuint source, ALenum param, ALint64SOFT* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETBOOLEANVZDIRECTSOFT)(ALCcontext* context, ALenum pname, ALboolean* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETDOUBLEVZDIRECTSOFT)(ALCcontext* context, ALenum pname, ALdouble* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETFLOATVZDIRECTSOFT)(ALCcontext* context, ALenum pname, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETINTEGERVZDIRECTSOFT)(ALCcontext* context, ALenum pname, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETINTEGER64VZDIRECTSOFT)(ALCcontext* context, ALenum pname, ALint64SOFT* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETPOINTERVZDIRECTSOFT)(ALCcontext* context, ALenum pname, ALvoid** valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALEFFECTIVZDIRECTSOFT)(ALCcontext* context, ALuint effect, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALEFFECTFVZDIRECTSOFT)(ALCcontext* context, ALuint effect, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETEFFECTIVZDIRECTSOFT)(ALCcontext* context, ALuint effect, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETEFFECTFVZDIRECTSOFT)(ALCcontext* context, ALuint effect, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALFILTERIVZDIRECTSOFT)(ALCcontext* context, ALuint filter, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALFILTERFVZDIRECTSOFT)(ALCcontext* context, ALuint filter, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETFILTERIVZDIRECTSOFT)(ALCcontext* context, ALuint filter, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETFILTERFVZDIRECTSOFT)(ALCcontext* context, ALuint filter, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALAUXILIARYEFFECTSLOTIVZDIRECTSOFT)(ALCcontext* context, ALuint effectslot, ALenum param, ALint const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALAUXILIARYEFFECTSLOTFVZDIRECTSOFT)(ALCcontext* context, ALuint effectslot, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETAUXILIARYEFFECTSLOTIVZDIRECTSOFT)(ALCcontext* context, ALuint effectslot, ALenum param, ALint* valptr, std::size_t count) noexcept;
typedef void (AL_APIENTRY*LPALGETAUXILIARYEFFECTSLOTFVZDIRECTSOFT)(ALCcontext* context, ALuint effectslot, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
#ifdef AL_ALEXT_PROTOTYPES
void AL_APIENTRY alListenerivzSOFT(ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alListenerfvzSOFT(ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetListenerivzSOFT(ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetListenerfvzSOFT(ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alBufferivzSOFT(ALuint buffer, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alBufferfvzSOFT(ALuint buffer, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBufferivzSOFT(ALuint buffer, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBufferfvzSOFT(ALuint buffer, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBufferPtrvzSOFT(ALuint buffer, ALenum param, ALvoid** valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourceivzSOFT(ALuint source, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourcefvzSOFT(ALuint source, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourcedvzSOFT(ALuint source, ALenum param, ALdouble const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourcei64vzSOFT(ALuint source, ALenum param, ALint64SOFT const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourceivzSOFT(ALuint source, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourcefvzSOFT(ALuint source, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourcedvzSOFT(ALuint source, ALenum param, ALdouble* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourcei64vzSOFT(ALuint source, ALenum param, ALint64SOFT* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBooleanvzSOFT(ALenum pname, ALboolean* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetDoublevzSOFT(ALenum pname, ALdouble* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetFloatvzSOFT(ALenum pname, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetIntegervzSOFT(ALenum pname, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetInteger64vzSOFT(ALenum pname, ALint64SOFT* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetPointervzSOFT(ALenum pname, ALvoid** valptr, std::size_t count) noexcept;
void AL_APIENTRY alEffectivzSOFT(ALuint effect, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alEffectfvzSOFT(ALuint effect, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetEffectivzSOFT(ALuint effect, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetEffectfvzSOFT(ALuint effect, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alFilterivzSOFT(ALuint filter, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alFilterfvzSOFT(ALuint filter, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetFilterivzSOFT(ALuint filter, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetFilterfvzSOFT(ALuint filter, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alAuxiliaryEffectSlotivzSOFT(ALuint effectslot, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alAuxiliaryEffectSlotfvzSOFT(ALuint effectslot, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetAuxiliaryEffectSlotivzSOFT(ALuint effectslot, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetAuxiliaryEffectSlotfvzSOFT(ALuint effectslot, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alListenerivzDirectSOFT(ALCcontext* context, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alListenerfvzDirectSOFT(ALCcontext* context, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetListenerivzDirectSOFT(ALCcontext* context, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetListenerfvzDirectSOFT(ALCcontext* context, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alBufferivzDirectSOFT(ALCcontext* context, ALuint buffer, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alBufferfvzDirectSOFT(ALCcontext* context, ALuint buffer, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBufferivzDirectSOFT(ALCcontext* context, ALuint buffer, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBufferfvzDirectSOFT(ALCcontext* context, ALuint buffer, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBufferPtrvzDirectSOFT(ALCcontext* context, ALuint buffer, ALenum param, ALvoid** valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourceivzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourcefvzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourcedvzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALdouble const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alSourcei64vzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALint64SOFT const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourceivzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourcefvzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourcedvzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALdouble* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetSourcei64vzDirectSOFT(ALCcontext* context, ALuint source, ALenum param, ALint64SOFT* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetBooleanvzDirectSOFT(ALCcontext* context, ALenum pname, ALboolean* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetDoublevzDirectSOFT(ALCcontext* context, ALenum pname, ALdouble* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetFloatvzDirectSOFT(ALCcontext* context, ALenum pname, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetIntegervzDirectSOFT(ALCcontext* context, ALenum pname, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetInteger64vzDirectSOFT(ALCcontext* context, ALenum pname, ALint64SOFT* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetPointervzDirectSOFT(ALCcontext* context, ALenum pname, ALvoid** valptr, std::size_t count) noexcept;
void AL_APIENTRY alEffectivzDirectSOFT(ALCcontext* context, ALuint effect, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alEffectfvzDirectSOFT(ALCcontext* context, ALuint effect, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetEffectivzDirectSOFT(ALCcontext* context, ALuint effect, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetEffectfvzDirectSOFT(ALCcontext* context, ALuint effect, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alFilterivzDirectSOFT(ALCcontext* context, ALuint filter, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alFilterfvzDirectSOFT(ALCcontext* context, ALuint filter, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetFilterivzDirectSOFT(ALCcontext* context, ALuint filter, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetFilterfvzDirectSOFT(ALCcontext* context, ALuint filter, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
void AL_APIENTRY alAuxiliaryEffectSlotivzDirectSOFT(ALCcontext* context, ALuint effectslot, ALenum param, ALint const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alAuxiliaryEffectSlotfvzDirectSOFT(ALCcontext* context, ALuint effectslot, ALenum param, ALfloat const* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetAuxiliaryEffectSlotivzDirectSOFT(ALCcontext* context, ALuint effectslot, ALenum param, ALint* valptr, std::size_t count) noexcept;
void AL_APIENTRY alGetAuxiliaryEffectSlotfvzDirectSOFT(ALCcontext* context, ALuint effectslot, ALenum param, ALfloat* valptr, std::size_t count) noexcept;
#endif
#endif

/* Non-standard exports. Not part of any extension. */
AL_API const ALchar* AL_APIENTRY alsoft_get_version(void) noexcept;

typedef void (ALC_APIENTRY*LPALSOFTLOGCALLBACK)(void *userptr, char level, const char *message, int length) noexcept;
void ALC_APIENTRY alsoft_set_log_callback(LPALSOFTLOGCALLBACK callback, void *userptr) noexcept;

/* Functions from abandoned extensions. Only here for binary compatibility. */
AL_API void AL_APIENTRY alSourceQueueBufferLayersSOFT(ALuint src, ALsizei nb,
    const ALuint *buffers) noexcept;

AL_API void AL_APIENTRY alAuxiliaryEffectSlotPlaySOFT(ALuint slotid) noexcept;
AL_API void AL_APIENTRY alAuxiliaryEffectSlotPlayvSOFT(ALsizei n, const ALuint *slotids) noexcept;
AL_API void AL_APIENTRY alAuxiliaryEffectSlotStopSOFT(ALuint slotid) noexcept;
AL_API void AL_APIENTRY alAuxiliaryEffectSlotStopvSOFT(ALsizei n, const ALuint *slotids) noexcept;

AL_API ALint64SOFT AL_APIENTRY alGetInteger64SOFT(ALenum pname) AL_API_NOEXCEPT;
AL_API void AL_APIENTRY alGetInteger64vSOFT(ALenum pname, ALint64SOFT *values) AL_API_NOEXCEPT;
ALint64SOFT AL_APIENTRY alGetInteger64DirectSOFT(ALCcontext *context, ALenum pname) AL_API_NOEXCEPT;
void AL_APIENTRY alGetInteger64vDirectSOFT(ALCcontext *context, ALenum pname, ALint64SOFT *values) AL_API_NOEXCEPT;

/* Not included in the public headers or export list, as a precaution for apps
 * that check these to determine the behavior of the multi-channel *32 formats.
 */
#define AL_FORMAT_MONO32                         0x1202
#define AL_FORMAT_STEREO32                       0x1203

#ifndef ALC_SOFTX_auxiliary_slot_request
#define ALC_SOFTX_auxiliary_slot_request 1
#define ALC_AUXILIARY_EFFECT_SLOTS_SOFT          0x19EE
#endif

#ifdef __cplusplus
} /* extern "C" */
#endif
/* NOLINTEND */

#endif /* INPROGEXT_H */
