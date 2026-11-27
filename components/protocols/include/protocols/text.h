#pragma once
// Normalizzazione dei nomi: minuscolo, senza accenti, slug con '-'.
#include <string>
#include <vector>

namespace proto {

// "Telecomando Salotto (è)" -> "telecomando-salotto-e"
std::string slugify(const std::string &utf8);

// true se `query` (già slug o testo libero) individua `name_slug`:
//   esatto, oppure la query è una sequenza di parole consecutive dello slug ("salotto" ⊂ "telecomando-salotto").
enum class NameMatch { None = 0, Partial = 1, Exact = 2 };
NameMatch match_name(const std::string &query_slug, const std::string &name_slug);

}  // namespace proto
