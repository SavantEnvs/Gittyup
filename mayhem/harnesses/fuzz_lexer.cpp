// Fuzz the source lexers the gittyup-indexer runs over every file of a
// repository (mirrors src/index/lexer_test.cpp): the first byte picks a lexer
// (an LPeg/scintillua lexer or the GenericLexer), the rest is lexed; string,
// comment and identifier-like lexemes are sub-lexed with GenericLexer just
// like the indexer does.
#include "fuzz_common.h"
#include "conf/Settings.h"
#include "index/GenericLexer.h"
#include "index/LPegLexer.h"
#include <QByteArray>
#include <QMap>
#include <cstddef>
#include <cstdint>

namespace {
const char *const kLexers[] = {"null",     "cpp",  "python", "lua",
                               "html",     "json", "markdown", "javascript",
                               "xml",      "bash", "rust",   "go",
                               "java",     "css",  "yaml",   "diff"};
const size_t kLexerCount = sizeof(kLexers) / sizeof(kLexers[0]);

GenericLexer *gGeneric = nullptr;
QMap<QByteArray, Lexer *> *gLexers = nullptr;
QByteArray gHome;

void walk(Lexer *lexer, int depth) {
  while (lexer->hasNext()) {
    Lexer::Lexeme lexeme = lexer->next();
    QByteArray text = lexeme.text;
    switch (lexeme.token) {
      case Lexer::String:
        text.remove(0, 1);
        text.chop(1);
        // fall through
      case Lexer::Comment:
      case Lexer::Preprocessor:
      case Lexer::Constant:
      case Lexer::Variable:
      case Lexer::Function:
      case Lexer::Class:
      case Lexer::Type:
      case Lexer::Label:
        if (depth == 0) {
          GenericLexer sub;
          if (sub.lex(text))
            walk(&sub, depth + 1);
        }
        break;
      default:
        break;
    }
  }
}
} // namespace

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  fuzz_app();
  gHome = Settings::lexerDir().path().toUtf8();
  gGeneric = new GenericLexer;
  gLexers = new QMap<QByteArray, Lexer *>;
  gLexers->insert("null", gGeneric);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1)
    return -1;
  QByteArray name = kLexers[data[0] % kLexerCount];
  // Lexers are created once per name and reused, as the indexer does; each
  // lex() call starts from the buffer alone.
  Lexer *lexer = gLexers->value(name);
  if (!lexer) {
    lexer = new LPegLexer(gHome, name, gGeneric);
    gLexers->insert(name, lexer);
  }
  QByteArray buffer(reinterpret_cast<const char *>(data + 1),
                    static_cast<qsizetype>(size - 1));
  if (lexer->lex(buffer))
    walk(lexer, 0);
  return 0;
}
