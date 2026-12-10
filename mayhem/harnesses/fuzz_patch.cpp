// Fuzz git::Patch's conflict handling: the conflict-marker scan of the
// working file (<<<<<<< ======= >>>>>>>) and its ConflictHunk line math in
// the Patch constructor, the diff.context value it reads from the repository
// config, and conflictResolution(), which deserialises .git/gittyup/conflicts
// with QDataStream. All three come from a repository Gittyup opens: the
// working file and the config arrive with a merge or a clone, and the
// conflicts file sits in the repository directory.
//
// The path reaches the code the way the diff view does: Repository::status()
// over the index, Diff::patch() for the conflicted path, then the hunk and
// line accessors and conflictResolution() for every hunk.
//
// Input: three records separated by the byte 0x00: the diff.context value
// (a config string, parsed by libgit2 as an int32), the conflicts file, the
// working file "file.txt" (the rest of the input, so it may hold 0x00).
// Fewer than two separators is rejected.
//
// State kept across inputs: one scratch repository from LLVMFuzzerInitialize
// whose index holds a three-stage conflict on "file.txt". Inputs never change
// the index; the three things they do change (file.txt, the conflicts file,
// diff.context) are all rewritten at the start of every input.
#include "fuzz_common.h"
#include "git/Config.h"
#include "git/Diff.h"
#include "git/Index.h"
#include "git/Patch.h"
#include "git/Repository.h"
#include "git2.h"
#include <QByteArray>
#include <QFile>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace {
git::Repository *gRepo = nullptr;
QString gWorkFile;
QString gConflictsFile;

void writeFile(const QString &path, const char *data, qsizetype size) {
  QFile file(path);
  if (!file.open(QFile::WriteOnly | QFile::Truncate))
    abort();
  if (file.write(data, size) != size)
    abort();
}

void addStage(git_index_entry *entry, git_repository *repo, const char *text) {
  memset(entry, 0, sizeof(*entry));
  entry->path = "file.txt";
  entry->mode = GIT_FILEMODE_BLOB;
  if (git_blob_create_from_buffer(&entry->id, repo, text, strlen(text)))
    abort();
}
} // namespace

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  fuzz_app();
  git::Repository::init();
  QString dir = fuzz_tmpdir("gittyup-patch");
  QByteArray path = dir.toUtf8();

  // One path with ancestor/ours/theirs stages, as a failed merge leaves it.
  // Set up through a raw libgit2 handle (git::Repository keeps its handle
  // private), then closed before Gittyup opens the repository.
  git_repository *repo = nullptr;
  if (git_repository_init(&repo, path.constData(), 0))
    abort();
  git_index *index = nullptr;
  if (git_repository_index(&index, repo))
    abort();
  git_index_entry anc, ours, theirs;
  addStage(&anc, repo, "base\n");
  addStage(&ours, repo, "ours\n");
  addStage(&theirs, repo, "theirs\n");
  if (git_index_conflict_add(index, &anc, &ours, &theirs) ||
      git_index_write(index))
    abort();
  git_index_free(index);
  git_repository_free(repo);

  gRepo = new git::Repository(git::Repository::open(dir));
  if (!gRepo->isValid())
    abort();
  gWorkFile = QDir(dir).filePath("file.txt");
  gConflictsFile = gRepo->appDir().filePath("conflicts");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const char *p = reinterpret_cast<const char *>(data);
  const char *end = p + size;
  const char *s1 = static_cast<const char *>(memchr(p, 0, size));
  if (!s1)
    return -1;
  const char *s2 = static_cast<const char *>(memchr(s1 + 1, 0, end - s1 - 1));
  if (!s2)
    return -1;
  QByteArray context(p, s1 - p);
  QByteArray conflicts(s1 + 1, s2 - s1 - 1);
  QByteArray work(s2 + 1, end - s2 - 1);

  // Reset all per-input state first.
  // The repository's own config object, the one Patch reads diff.context from.
  gRepo->gitConfig().setValue("diff.context", QString::fromUtf8(context));
  writeFile(gConflictsFile, conflicts.constData(), conflicts.size());
  writeFile(gWorkFile, work.constData(), work.size());

  git::Index index = gRepo->index();
  git::Diff diff = gRepo->status(index, nullptr);
  if (!diff.isValid())
    return 0;
  for (int d = 0; d < diff.count(); ++d) {
    if (diff.status(d) != GIT_DELTA_CONFLICTED)
      continue;
    git::Patch patch = diff.patch(d);
    if (!patch.isValid())
      continue;
    (void)patch.isLfsPointer();
    int count = patch.count();
    for (int h = 0; h < count; ++h) {
      int lines = patch.lineCount(h);
      for (int l = 0; l < lines; ++l) {
        (void)patch.lineOrigin(h, l);
        (void)patch.lineNumber(h, l);
        (void)patch.lineContent(h, l);
      }
      (void)patch.conflictResolution(h);
    }
  }
  return 0;
}
