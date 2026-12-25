#include "audio.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace openvoice_ext {
namespace {

std::uint32_t Le(const unsigned char* p, int bytes) {
  std::uint32_t value = 0;
  for (int i = 0; i < bytes; ++i)
    value |= static_cast<std::uint32_t>(p[i]) << (8 * i);
  return value;
}

}  // namespace

bool ParseWav(std::span<const unsigned char> bytes, Audio* out,
              std::string* error) {
  const auto fail = [&](const char* why) {
    *error = why;
    return false;
  };
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
      std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
    return fail("not a RIFF WAV file");
  int format = 0, channels = 0, bits = 0, rate = 0;
  std::size_t at = 12;
  while (at + 8 <= bytes.size()) {
    const unsigned char* chunk = bytes.data() + at;
    const std::size_t size = Le(chunk + 4, 4);
    const std::size_t have = std::min(size, bytes.size() - at - 8);
    if (std::memcmp(chunk, "fmt ", 4) == 0 && have >= 16) {
      format = static_cast<int>(Le(chunk + 8, 2));
      channels = static_cast<int>(Le(chunk + 10, 2));
      rate = static_cast<int>(Le(chunk + 12, 4));
      bits = static_cast<int>(Le(chunk + 22, 2));
      if (format == 0xFFFE && have >= 26)  // WAVE_FORMAT_EXTENSIBLE
        format = static_cast<int>(Le(chunk + 32, 2));
    } else if (std::memcmp(chunk, "data", 4) == 0) {
      const bool pcm = format == 1 && (bits == 16 || bits == 24 || bits == 32);
      const bool real = format == 3 && bits == 32;
      if ((!pcm && !real) || channels < 1 || channels > 16 || rate < 1000 ||
          rate > 192000)
        return fail("unsupported WAV format (use PCM 16/24/32 or float 32)");
      // 0xFFFFFFFF: tamano desconocido, de quien escribe el WAV en directo.
      if (size > have && size != 0xFFFFFFFFu) return fail("truncated WAV file");
      const int width = bits / 8;
      const std::size_t frames =
          have / static_cast<std::size_t>(width * channels);
      out->rate = rate;
      out->samples.assign(frames, 0.0F);
      const unsigned char* p = chunk + 8;
      for (std::size_t i = 0; i < frames; ++i) {
        float sum = 0.0F;
        for (int c = 0; c < channels; ++c, p += width) {
          const std::uint32_t raw = Le(p, width);
          float value = 0.0F;
          if (real) {
            std::memcpy(&value, &raw, sizeof value);
            if (!(value >= -8.0F && value <= 8.0F)) value = 0.0F;  // NaN, inf
          } else {
            const auto scaled = static_cast<std::int32_t>(raw << (32 - bits));
            value = static_cast<float>(scaled) / 2147483648.0F;
          }
          sum += value;
        }
        out->samples[i] = sum / static_cast<float>(channels);
      }
      return true;
    }
    at += 8 + size + (size & 1);
  }
  return fail("WAV file without audio data");
}

bool DecodeBase64(const std::string& text, std::vector<unsigned char>* out) {
  out->clear();
  std::uint32_t buffer = 0;
  int bits = 0;
  bool padded = false;
  for (const char c : text) {
    int value = 0;
    if (c >= 'A' && c <= 'Z') value = c - 'A';
    else if (c >= 'a' && c <= 'z') value = c - 'a' + 26;
    else if (c >= '0' && c <= '9') value = c - '0' + 52;
    else if (c == '+') value = 62;
    else if (c == '/') value = 63;
    else if (c == '=') { padded = true; continue; }
    else if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
    else return false;
    if (padded) return false;
    buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out->push_back(static_cast<unsigned char>(buffer >> bits));
    }
  }
  return true;
}

std::vector<std::size_t> SplitLengths(std::span<const float> samples, int rate,
                                      double max_seconds) {
  std::vector<std::size_t> out;
  const auto second = static_cast<std::size_t>(rate);
  const auto limit = std::max(
      static_cast<std::size_t>(max_seconds * rate), 2 * second);
  const std::size_t frame = std::max<std::size_t>(second / 50, 1);  // 20 ms
  std::size_t start = 0;
  while (samples.size() - start > limit) {
    const std::size_t left = samples.size() - start;
    const std::size_t low = limit / 2;
    const std::size_t high = std::min(limit, left - second);
    std::size_t best = high;
    double quietest = -1.0;
    for (std::size_t at = low; at + frame <= high; at += frame) {
      double energy = 0.0;
      for (std::size_t i = 0; i < frame; ++i) {
        const double x = samples[start + at + i];
        energy += x * x;
      }
      // A igualdad de silencio, el corte mas tardio.
      if (quietest < 0.0 || energy <= quietest) {
        quietest = energy;
        best = at + frame / 2;
      }
    }
    out.push_back(best);
    start += best;
  }
  if (samples.size() > start) out.push_back(samples.size() - start);
  return out;
}

}  // namespace openvoice_ext
