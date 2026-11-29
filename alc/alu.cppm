module;

#include "alc/alu.hpp"

export module alc.alu;

export {
    using ::GainMixMax;
    using ::CompatFlags;
    using ::CompatFlagBitset;

    using ::aluInit;
    using ::aluInitRenderer;
    using ::aluInitEffectPanning;
}
