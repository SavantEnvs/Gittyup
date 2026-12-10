// Fuzz Gittyup's search query language: Query::parseQuery (GenericLexer +
// recursive-descent parser for fields, phrases, wildcards, dates, booleans),
// then the parsed tree's toString()/terms().
#include "fuzz_common.h"
#include "index/Query.h"
#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  fuzz_app();
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  QString text = QString::fromUtf8(reinterpret_cast<const char *>(data),
                                   static_cast<qsizetype>(size));
  QueryRef query = Query::parseQuery(text);
  if (query) {
    QString str = query->toString();
    QList<Index::Term> terms = query->terms();
    // Round trip: re-parse the canonical form.
    QueryRef again = Query::parseQuery(str);
    if (again)
      (void)again->toString();
    (void)terms.size();
  }
  return 0;
}
