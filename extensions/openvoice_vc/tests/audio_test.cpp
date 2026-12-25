// g++ -std=c++20 -I../src audio_test.cpp ../src/audio.cpp && ./a.out
#include <cstdio>
#include <numeric>

#include "audio.hpp"

using namespace openvoice_ext;

static int failures = 0;
static void Check(bool ok, const char* what) {
  if (!ok) {
    ++failures;
    std::printf("FAIL: %s\n", what);
  }
}

int main() {
  constexpr int rate = 16000;
  for (const double seconds : {0.6, 5.0, 12.0, 12.01, 13.0, 90.0, 599.0}) {
    std::vector<float> x(static_cast<std::size_t>(seconds * rate), 0.5F);
    const auto pieces = SplitLengths(x, rate, 12.0);
    Check(std::accumulate(pieces.begin(), pieces.end(), std::size_t{0}) ==
              x.size(), "lengths add up");
    for (const auto n : pieces) {
      Check(n <= 12 * rate, "chunk within limit");
      Check(n >= rate || x.size() < rate, "chunk at least 1 s");
    }
  }
  std::vector<float> x(20 * rate, 0.5F);
  for (int i = 9 * rate; i < 9 * rate + rate / 2; ++i) x[i] = 0.0F;
  const auto pieces = SplitLengths(x, rate, 12.0);
  Check(pieces.size() == 2 && pieces[0] >= 9 * rate &&
            pieces[0] <= 9 * rate + rate / 2, "cuts in the silence");

  std::vector<unsigned char> bytes;
  Check(DecodeBase64("aG9s\nYQ==", &bytes) && bytes.size() == 4 &&
            bytes[0] == 'h' && bytes[3] == 'a', "base64");
  Check(!DecodeBase64("a*b", &bytes), "bad base64");

  // Estereo de 16 bits: 1 muestra (0.5, -0.5) mezcla a 0.
  const unsigned char wav[] = {
      'R','I','F','F', 40,0,0,0, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0,
      1,0, 2,0, 0x80,0x3e,0,0, 0,0xfa,0,0, 4,0, 16,0,
      'd','a','t','a', 4,0,0,0, 0x00,0x40, 0x00,0xc0};
  Audio audio;
  std::string error;
  Check(ParseWav(wav, &audio, &error) && audio.rate == rate &&
            audio.samples.size() == 1 && audio.samples[0] == 0.0F, "wav");
  Check(!ParseWav({wav, 20}, &audio, &error), "truncated header");
  Check(!ParseWav({wav, sizeof wav - 2}, &audio, &error), "truncated data");
  Check(!ParseWav({}, &audio, &error), "empty wav");

  std::printf("%s (%d failures)\n", failures ? "FAILED" : "OK", failures);
  return failures != 0;
}
