#include <new>

#include "micro_mp3/mp3_decoder.h"
#include "mp3_decoder.h"

struct extra_mp3_decoder {
    explicit extra_mp3_decoder(uint8_t channels) : decoder(channels), channels(channels) {}
    micro_mp3::Mp3Decoder decoder;
    uint8_t channels;
};

extra_mp3_decoder_t *extra_mp3_decoder_new(unsigned channels)
{
    return new (std::nothrow) extra_mp3_decoder(channels);
}

void extra_mp3_decoder_free(extra_mp3_decoder_t *decoder)
{
    delete decoder;
}

extra_mp3_result_t extra_mp3_decode(extra_mp3_decoder_t *decoder, const uint8_t *bytes, size_t size, size_t *used,
    int16_t *samples, size_t *frames)
{
    size_t taken = 0, made = 0;
    const micro_mp3::Mp3Result result = decoder->decoder.decode(bytes, size, reinterpret_cast<uint8_t *>(samples),
        *frames * decoder->channels * sizeof *samples, taken, made);
    *used = taken;
    *frames = made;
    switch (result) {
    case micro_mp3::MP3_OK:
    case micro_mp3::MP3_NEED_MORE_DATA: return EXTRA_MP3_OK;
    case micro_mp3::MP3_STREAM_INFO_READY:
    case micro_mp3::MP3_STREAM_INFO_CHANGED: return EXTRA_MP3_FORMAT;
    case micro_mp3::MP3_ALLOCATION_FAILED: return EXTRA_MP3_NO_MEMORY;
    default: return EXTRA_MP3_DAMAGED;
    }
}

uint32_t extra_mp3_rate(const extra_mp3_decoder_t *decoder)
{
    return decoder->decoder.get_sample_rate();
}
