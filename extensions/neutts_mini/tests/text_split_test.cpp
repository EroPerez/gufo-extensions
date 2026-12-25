// Prueba de la division de textos; no necesita Gufo ni el modelo.
//   g++ -std=c++20 -Wall -Wextra -I../src text_split_test.cpp ../src/text_split.cpp
#include <cstdio>
#include <string>
#include <vector>

#include "text_split.hpp"

using neutts_ext::CodePoints;
using neutts_ext::SplitText;

static int failures = 0;

static void Expect(const std::string& text, std::size_t max,
                   const std::vector<std::string>& wanted) {
  const auto got = SplitText(text, max);
  if (got == wanted) return;
  ++failures;
  std::printf("FAIL \"%s\" (%zu):\n", text.c_str(), max);
  for (const auto& piece : got) std::printf("  [%s]\n", piece.c_str());
}

int main() {
  Expect("Hola.", 300, {"Hola."});
  Expect("", 300, {});
  Expect("  ... !! ", 300, {});
  Expect("Uno dos. Tres cuatro.", 12, {"Uno dos.", "Tres cuatro."});
  // Los decimales no son finales de frase.
  Expect("Vale 3.5 euros hoy", 10, {"Vale 3.5", "euros hoy"});
  Expect("alfa, beta gamma delta", 12, {"alfa,", "beta gamma", "delta"});
  Expect("abcdefghij", 4, {"abcd", "efgh", "ij"});
  // UTF-8: se cuentan caracteres y no se parte ninguno.
  Expect("\u4f60\u597d\u3002\u518d\u89c1\u3002", 4,
         {"\u4f60\u597d\u3002", "\u518d\u89c1\u3002"});
  Expect("\u00bfQu\u00e9?\n\u00a1Ya!", 6, {"\u00bfQu\u00e9?", "\u00a1Ya!"});

  std::string large;
  for (int i = 0; i < 500; ++i) large += "palabra ";
  std::size_t words = 0;
  for (const auto& piece : SplitText(large, 300)) {
    if (CodePoints(piece) > 300) ++failures;
    words += (CodePoints(piece) + 1) / 8;
  }
  if (words != 500) ++failures;

  std::printf("%s (%d failures)\n", failures ? "FAILED" : "OK", failures);
  return failures ? 1 : 0;
}
