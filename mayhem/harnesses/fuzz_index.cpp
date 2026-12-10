// Fuzz Gittyup's on-disk search index (<gitdir>/gittyup/index/{version,ids,
// dict,post,prox}) together with a search query, through the public Index
// API the GUI uses: Index(repo) reads ids/dict, then commits(query) evaluates
// the query against post/prox, and fieldMap()/postings() walk the postings.
//
// Input layout: five length-prefixed records (u32 little-endian length, then
// bytes) for version, ids, dict, post, prox; the remaining bytes are the
// query (UTF-8). A short input is rejected.
//
// State kept across inputs: one scratch git repository with a single commit,
// created in LLVMFuzzerInitialize. Every input rewrites all five index files
// before constructing a new Index, so nothing an input writes survives into
// the next one.
#include "fuzz_common.h"
#include "git/Commit.h"
#include "git/Repository.h"
#include "git2.h"
#include "index/Index.h"
#include <QFile>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace {
git::Repository *gRepo = nullptr;
const char *const kFiles[] = {"version", "ids", "dict", "post", "prox"};

void makeRepo() {
  QString dir = fuzz_tmpdir("gittyup-index");
  git_repository *raw = nullptr;
  if (git_repository_init(&raw, dir.toUtf8().constData(), 0) != 0)
    abort();
  // One commit with a fixed signature so its id is stable (seeds name it).
  git_signature *sig = nullptr;
  git_signature_new(&sig, "Fuzz Author", "fuzz@example.com", 1000000000, 0);
  git_index *idx = nullptr;
  git_repository_index(&idx, raw);
  git_oid tree_id, commit_id;
  git_index_write_tree(&tree_id, idx);
  git_tree *tree = nullptr;
  git_tree_lookup(&tree, raw, &tree_id);
  if (git_commit_create_v(&commit_id, raw, "HEAD", sig, sig, nullptr,
                          "initial commit\n", tree, 0) != 0)
    abort();
  git_tree_free(tree);
  git_index_free(idx);
  git_signature_free(sig);
  git_repository_free(raw);
  gRepo = new git::Repository(git::Repository::open(dir));
  if (!gRepo->isValid())
    abort();
}

bool take(const uint8_t *&p, size_t &n, QByteArray &out) {
  if (n < 4)
    return false;
  uint32_t len;
  memcpy(&len, p, 4);
  p += 4;
  n -= 4;
  if (len > n)
    return false;
  out = QByteArray(reinterpret_cast<const char *>(p), len);
  p += len;
  n -= len;
  return true;
}
} // namespace

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  fuzz_app();
  git::Repository::init();
  makeRepo();
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  QByteArray parts[5];
  const uint8_t *p = data;
  size_t n = size;
  for (QByteArray &part : parts)
    if (!take(p, n, part))
      return -1;
  QString query =
      QString::fromUtf8(reinterpret_cast<const char *>(p), (qsizetype)n);

  QDir dir = Index::indexDir(*gRepo);
  for (int i = 0; i < 5; ++i) {
    QFile f(dir.filePath(kFiles[i]));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
      abort();
    f.write(parts[i]);
  }

  try {
    Index index(*gRepo);
    if (!query.isEmpty()) {
      QList<git::Commit> commits = index.commits(query);
      for (const git::Commit &c : commits)
        (void)c.summary();
    }
    (void)index.fieldMap(QString());
    if (!query.isEmpty())
      (void)index.fieldMap(query.left(4));
    QList<Index::Posting> all =
        index.postings([](const QByteArray &) { return true; });
    (void)index.commits(all);
  } catch (const std::runtime_error &) {
    // MmapFileReader::open throws when an (empty) file cannot be mapped; the
    // GUI treats that as "no index".
  }
  return 0;
}
