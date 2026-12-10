// Fuzz git::Repository::blame and the git::Blame accessors the blame margin
// uses (count/index/line/id/message/signature/isCommitted/updated).
//
// The input describes two commits of one file "file.txt": for each, an
// author line, a committer line (raw, attacker-controlled, as they would
// arrive in a cloned repository) and the file contents. They are written as
// raw commit objects, the second a child of the first; then blame is run from
// the second commit, and finally updated() re-blames a third buffer.
//
// Input: seven records separated by the byte 0x00: author1, committer1,
// content1, author2, committer2, content2, buffer. Fewer than six separators
// is rejected.
//
// State kept across inputs: one scratch repository from LLVMFuzzerInitialize,
// opened twice (git::Repository for blame, a raw libgit2 handle to write the
// objects). The loose objects an input writes are deleted after it, so only
// content-addressed (immutable) cache entries can carry over.
#include "fuzz_common.h"
#include "git/Blame.h"
#include "git/Commit.h"
#include "git/Id.h"
#include "git/Repository.h"
#include "git/Signature.h"
#include "git2.h"
#include <QByteArray>
#include <QList>
#include <cstddef>
#include <cstdint>

namespace {
git::Repository *gRepo = nullptr;
git_repository *gRaw = nullptr;
QString gObjects;

bool writeCommit(git_odb *odb, git_repository *repo, const QByteArray &author,
                 const QByteArray &committer, const QByteArray &content,
                 const git_oid *parent, git_oid *out) {
  git_oid blob_id, tree_id;
  if (git_blob_create_from_buffer(&blob_id, repo, content.constData(),
                                  content.size()))
    return false;
  git_treebuilder *tb = nullptr;
  if (git_treebuilder_new(&tb, repo, nullptr))
    return false;
  int err = git_treebuilder_insert(nullptr, tb, "file.txt", &blob_id,
                                   GIT_FILEMODE_BLOB);
  if (!err)
    err = git_treebuilder_write(&tree_id, tb);
  git_treebuilder_free(tb);
  if (err)
    return false;
  QByteArray raw = "tree " + QByteArray(git_oid_tostr_s(&tree_id)) + "\n";
  if (parent)
    raw += "parent " + QByteArray(git_oid_tostr_s(parent)) + "\n";
  raw += "author " + author + "\ncommitter " + committer + "\n\nmessage\n";
  return git_odb_write(out, odb, raw.constData(), raw.size(),
                       GIT_OBJECT_COMMIT) == 0;
}
} // namespace

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  fuzz_app();
  git::Repository::init();
  QString dir = fuzz_tmpdir("gittyup-blame");
  gRepo = new git::Repository(git::Repository::init(dir));
  if (!gRepo->isValid())
    abort();
  if (git_repository_open(&gRaw, dir.toUtf8().constData()))
    abort();
  gObjects = QDir(dir).filePath(".git/objects");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  QList<QByteArray> parts =
      QByteArray(reinterpret_cast<const char *>(data), (qsizetype)size)
          .split('\0');
  if (parts.size() < 7)
    return -1;

  git_repository *repo = gRaw;
  git_odb *odb = nullptr;
  if (git_repository_odb(&odb, repo))
    abort();
  git_oid c1, c2;
  if (writeCommit(odb, repo, parts[0], parts[1], parts[2], nullptr, &c1) &&
      writeCommit(odb, repo, parts[3], parts[4], parts[5], &c1, &c2)) {
    git::Commit commit = gRepo->lookupCommit(git::Id(&c2));
    if (commit.isValid()) {
      git::Blame blame = gRepo->blame("file.txt", commit);
      if (blame.isValid()) {
        int count = blame.count();
        for (int i = 0; i < count; ++i) {
          (void)blame.line(i);
          (void)blame.id(i).toString();
          (void)blame.message(i);
          git::Signature sig = blame.signature(i);
          if (sig.isValid()) {
            (void)sig.name();
            (void)sig.email();
            (void)sig.date();
          }
          (void)blame.isCommitted(i);
        }
        for (int line = 0; line < parts[5].count('\n') + 2; ++line)
          (void)blame.index(line);
        git::Blame updated = blame.updated(parts[6]);
        if (updated.isValid()) {
          for (int i = 0; i < updated.count(); ++i) {
            (void)updated.line(i);
            (void)updated.id(i);
            (void)updated.isCommitted(i);
            (void)updated.signature(i).isValid();
          }
        }
      }
    }
  }
  git_odb_free(odb);
  QDir objects(gObjects);
  for (const QString &sub :
       objects.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    if (sub.size() == 2)
      QDir(objects.filePath(sub)).removeRecursively();
  }
  return 0;
}
