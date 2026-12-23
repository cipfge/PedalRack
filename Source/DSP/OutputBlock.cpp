#include "OutputBlock.h"

void OutputBlock::prepare(const Spec& spec)
{
    level.prepare(spec.sampleRate);
}

void OutputBlock::reset() noexcept
{
    level.reset();
}

void OutputBlock::process(Audio audio) noexcept
{
    level.process(audio);
}
