#include "text_split.hpp"

#include <algorithm>

namespace neutts_ext {
namespace {

std::size_t SequenceLength(unsigned char lead) {
  if (lead < 0x80) return 1;
  if ((lead & 0xE0) == 0xC0) return 2;
  if ((lead & 0xF0) == 0xE0) return 3;
  if ((lead & 0xF8) == 0xF0) return 4;
  return 1;
}

std::vector<std::string_view> Characters(std::string_view text) {
  std::vector<std::string_view> out;
  for (std::size_t i = 0; i < text.size();) {
    const std::size_t n = std::min(
        SequenceLength(static_cast<unsigned char>(text[i])), text.size() - i);
    out.push_back(text.substr(i, n));
    i += n;
  }
  return out;
}

bool IsSpace(std::string_view c) {
  return c == " " || c == "\t" || c == "\n" || c == "\r" || c == "\v" ||
         c == "\f" || c == "\u3000";
}

// Signos que acaban frase. Los ASCII solo cuentan si despues viene un espacio
// o el final, para no partir "3.5" ni "neuphonic.com".
bool EndsSentence(const std::vector<std::string_view>& c, std::size_t i) {
  const std::string_view s = c[i];
  if (s == "\n" || s == "\u3002" || s == "\uFF01" || s == "\uFF1F" ||
      s == "\uFF1B")
    return true;
  if (s == "." || s == "!" || s == "?" || s == ";" || s == "\u2026")
    return i + 1 == c.size() || IsSpace(c[i + 1]);
  return false;
}

bool EndsClause(const std::vector<std::string_view>& c, std::size_t i) {
  const std::string_view s = c[i];
  if (s == "\uFF0C" || s == "\u3001" || s == "\uFF1A") return true;
  if (s == "," || s == ":")
    return i + 1 == c.size() || IsSpace(c[i + 1]);
  return false;
}

// Signos no ASCII que no son nada que decir.
bool IsPunctuation(std::string_view c) {
  if (c.size() == 1) {
    const auto b = static_cast<unsigned char>(c[0]);
    return !((b >= '0' && b <= '9') || (b >= 'a' && b <= 'z') ||
             (b >= 'A' && b <= 'Z'));
  }
  static constexpr std::string_view kMarks[] = {
      "\u3000", "\u3001", "\u3002", "\uFF01", "\uFF1F", "\uFF0C", "\uFF1A",
      "\uFF1B", "\u2026", "\u2014", "\u2013", "\u00BF", "\u00A1", "\u00AB",
      "\u00BB", "\u201C", "\u201D", "\u2018", "\u2019", "\u300C", "\u300D"};
  return std::find(std::begin(kMarks), std::end(kMarks), c) != std::end(kMarks);
}

void Append(const std::vector<std::string_view>& c, std::size_t begin,
            std::size_t end, std::vector<std::string>* out) {
  while (begin < end && IsSpace(c[begin])) ++begin;
  while (end > begin && IsSpace(c[end - 1])) --end;
  bool speakable = false;
  std::string piece;
  for (std::size_t i = begin; i < end; ++i) {
    speakable = speakable || !IsPunctuation(c[i]);
    piece.append(c[i] == "\n" || c[i] == "\r" ? std::string_view(" ") : c[i]);
  }
  if (speakable) out->push_back(std::move(piece));
}

}  // namespace

std::size_t CodePoints(std::string_view text) {
  return Characters(text).size();
}

std::vector<std::string> SplitText(std::string_view text,
                                   std::size_t max_chars) {
  const auto c = Characters(text);
  const std::size_t limit = std::max<std::size_t>(max_chars, 1);
  std::vector<std::string> out;
  std::size_t start = 0;
  while (start < c.size()) {
    if (IsSpace(c[start])) {
      ++start;
      continue;
    }
    if (c.size() - start <= limit) {
      Append(c, start, c.size(), &out);
      break;
    }
    // El ultimo corte posible de cada clase dentro de la ventana.
    std::size_t sentence = 0, clause = 0, space = 0;
    for (std::size_t i = start; i < start + limit; ++i) {
      if (EndsSentence(c, i)) sentence = i + 1;
      if (EndsClause(c, i)) clause = i + 1;
      if (IsSpace(c[i])) space = i + 1;
    }
    const std::size_t cut = sentence > start ? sentence
                            : clause > start ? clause
                            : space > start  ? space
                                             : start + limit;
    Append(c, start, cut, &out);
    start = cut;
  }
  return out;
}

}  // namespace neutts_ext
