// Shared setup for the Gittyup harnesses: one QCoreApplication per process
// (Gittyup's Settings/Index use QSettings and QDir, which need it) and a
// scratch directory under $TMPDIR. No display is needed.
#pragma once
#include <QCoreApplication>
#include <QDir>
#include <cstdlib>
#include <string>

static inline QCoreApplication *fuzz_app() {
  static int argc = 1;
  static char name[] = "gittyup-fuzz";
  static char *argv[] = {name, nullptr};
  static QCoreApplication *app = nullptr;
  if (!app) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QCoreApplication::setOrganizationName("gittyup-fuzz");
    QCoreApplication::setApplicationName("gittyup-fuzz");
    app = new QCoreApplication(argc, argv);
  }
  return app;
}

// A fresh private directory under $TMPDIR (falls back to /tmp).
static inline QString fuzz_tmpdir(const char *tag) {
  const char *t = getenv("TMPDIR");
  std::string tmpl = std::string(t && *t ? t : "/tmp") + "/" + tag + "-XXXXXX";
  char *d = mkdtemp(&tmpl[0]);
  return d ? QString::fromUtf8(d) : QString();
}
