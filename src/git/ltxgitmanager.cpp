#include <cmath>
#include <vector>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringConverter>
#include <QtConcurrent/QtConcurrentRun>

#include <git2.h>

#include <git/LtxGitManager>

LTX_NAMESPACE

namespace
{

QString lastGitError(int code)
{
    const git_error *err = git_error_last();

    if (err && err->message && err->message[0] != '\0') {
        return QString::fromUtf8(err->message);
    }

    return QStringLiteral("libgit2 error (%1)").arg(code);
}

QString oidToString(const git_oid *oid)
{
    if (!oid) {
        return QString();
    }

    char buf[65] = {0};
    git_oid_tostr(buf, sizeof(buf), oid);
    return QString::fromLatin1(buf);
}

QString cleanAbsPath(const QString &path)
{
    if (path.isEmpty()) {
        return QString();
    }

    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

QString stateToLabel(int state)
{
    switch (state) {
    case GIT_REPOSITORY_STATE_MERGE:                   return QStringLiteral("Merge");
    case GIT_REPOSITORY_STATE_REVERT:
    case GIT_REPOSITORY_STATE_REVERT_SEQUENCE:         return QStringLiteral("Revert");
    case GIT_REPOSITORY_STATE_CHERRYPICK:
    case GIT_REPOSITORY_STATE_CHERRYPICK_SEQUENCE:     return QStringLiteral("Cherry-Pick");
    case GIT_REPOSITORY_STATE_BISECT:                  return QStringLiteral("Bisect");
    case GIT_REPOSITORY_STATE_REBASE:
    case GIT_REPOSITORY_STATE_REBASE_INTERACTIVE:
    case GIT_REPOSITORY_STATE_REBASE_MERGE:            return QStringLiteral("Rebase");
    default:                                           return QString();
    }
}

QString deltaStatusToString(git_delta_t status)
{
    switch (status) {
    case GIT_DELTA_ADDED:      return QStringLiteral("Added");
    case GIT_DELTA_DELETED:    return QStringLiteral("Deleted");
    case GIT_DELTA_MODIFIED:   return QStringLiteral("Modified");
    case GIT_DELTA_RENAMED:    return QStringLiteral("Renamed");
    case GIT_DELTA_COPIED:     return QStringLiteral("Copied");
    case GIT_DELTA_TYPECHANGE: return QStringLiteral("Typechange");
    default:                   return QStringLiteral("Modified");
    }
}

bool createSignature(git_repository *repo, git_signature **outSig)
{
    if (repo && git_signature_default(outSig, repo) == 0) {
        return true;
    }

    DEF_SETTINGS;
    QString name = GET_SETTINGS_WITH("Git/AuthorName", QString, QString()).trimmed();
    QString email = GET_SETTINGS_WITH("Git/AuthorEmail", QString, QString()).trimmed();
    if (name.isEmpty()) {
        name = QStringLiteral("TeXnical User");
    }

    if (email.isEmpty()) {
        email = QStringLiteral("local@texnical");
    }

    return git_signature_now(outSig, name.toUtf8().constData(), email.toUtf8().constData()) == 0;
}

class StrArrayBuilder
{
public:
    explicit StrArrayBuilder(const QStringList &paths)
    {
        m_bytes.reserve(paths.size());
        m_ptrs.reserve(paths.size());
        for (const QString &p : paths) {
            m_bytes.push_back(p.toUtf8());
        }

        for (QByteArray &b : m_bytes) {
            m_ptrs.push_back(b.data());
        }

        m_array.strings = m_ptrs.empty() ? nullptr : m_ptrs.data();
        m_array.count = m_ptrs.size();
    }

    const git_strarray *get() const { return &m_array; }
    git_strarray *mutableGet() { return &m_array; }

private:
    std::vector<QByteArray> m_bytes;
    std::vector<char *> m_ptrs;
    git_strarray m_array{};
};

LtxGitRepoInfo readRepoInfo(git_repository *repo, const QString &source)
{
    LtxGitRepoInfo info;
    if (!repo) {
        return info;
    }

    info.valid = true;
    info.discoverySource = source;

    const char *workdir = git_repository_workdir(repo);
    const char *gitdir = git_repository_path(repo);
    info.workDir = workdir ? cleanAbsPath(QString::fromUtf8(workdir)) : QString();
    info.gitDir = gitdir ? cleanAbsPath(QString::fromUtf8(gitdir)) : QString();
    info.isUnborn = (git_repository_head_unborn(repo) == 1);
    info.isDetached = (git_repository_head_detached(repo) == 1);
    info.stateLabel = stateToLabel(git_repository_state(repo));

    if (!info.isUnborn) {
        git_reference *headRef = nullptr;
        if (git_repository_head(&headRef, repo) == 0 && headRef) {
            if (const git_oid *oid = git_reference_target(headRef)) {
                info.headOid = oidToString(oid);
            }

            if (!info.isDetached) {
                const char *shorthand = git_reference_shorthand(headRef);
                if (shorthand) {
                    info.currentBranch = QString::fromUtf8(shorthand);
                }
            }

            git_reference_free(headRef);
        }
    } else {
        git_reference *symHead = nullptr;
        if (git_reference_lookup(&symHead, repo, "HEAD") == 0 && symHead) {
            const char *symTarget = git_reference_symbolic_target(symHead);
            if (symTarget) {
                QString refName = QString::fromUtf8(symTarget);
                if (refName.startsWith(QLatin1String("refs/heads/"))) {
                    refName = refName.mid(11);
                }

                info.currentBranch = refName;
            }

            git_reference_free(symHead);
        }
    }

    return info;
}

bool tryOpenExact(const QString &dirPath, git_repository **outRepo)
{
    if (dirPath.isEmpty()) {
        return false;
    }

    const QByteArray utf8 = dirPath.toUtf8();
    return git_repository_open_ext(outRepo, utf8.constData(), GIT_REPOSITORY_OPEN_NO_SEARCH, nullptr) == 0;
}

bool tryDiscoverUpward(const QString &startPath, git_repository **outRepo)
{
    if (startPath.isEmpty()) {
        return false;
    }

    git_buf discovered = GIT_BUF_INIT;
    const QByteArray utf8 = startPath.toUtf8();
    const int rc = git_repository_discover(&discovered, utf8.constData(), 0, nullptr);
    if (rc != 0 || !discovered.ptr) {
        git_buf_dispose(&discovered);
        return false;
    }

    const int openRc = git_repository_open(outRepo, discovered.ptr);
    git_buf_dispose(&discovered);
    return openRc == 0;
}

bool readFileBytesFromWorkdir(const QString &absPath, QByteArray &outBytes)
{
    QFile f(absPath);

    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }

    outBytes = f.readAll();
    return true;
}

bool readBlobFromTree(git_repository *repo, const git_tree *tree, const QString &relPath,
    QByteArray &outBytes, bool *outBinary = nullptr)
{
    outBytes.clear();
    if (outBinary) *outBinary = false;
    if (!repo || !tree || relPath.isEmpty()) {
        return false;
    }

    git_tree_entry *entry = nullptr;
    const QByteArray pathUtf8 = relPath.toUtf8();
    if (git_tree_entry_bypath(&entry, tree, pathUtf8.constData()) != 0) {
        return false;
    }

    git_object *obj = nullptr;
    const int rc = git_tree_entry_to_object(&obj, repo, entry);
    git_tree_entry_free(entry);
    if (rc != 0 || !obj) {
        return false;
    }

    if (git_object_type(obj) != GIT_OBJECT_BLOB) {
        git_object_free(obj);
        return false;
    }

    const git_blob *blob = reinterpret_cast<const git_blob *>(obj);
    const char *raw = static_cast<const char *>(git_blob_rawcontent(blob));
    const git_object_size_t sz = git_blob_rawsize(blob);
    if (outBinary) {
        *outBinary = (git_blob_is_binary(blob) == 1);
    }

    if (raw && sz > 0) {
        outBytes = QByteArray(raw, static_cast<int>(sz));
    }

    git_object_free(obj);
    return true;
}

bool readBlobFromIndex(git_repository *repo, const QString &relPath, QByteArray &outBytes)
{
    outBytes.clear();
    git_index *index = nullptr;
    if (git_repository_index(&index, repo) != 0) {
        return false;
    }

    const QByteArray pathUtf8 = relPath.toUtf8();
    const git_index_entry *entry = git_index_get_bypath(index, pathUtf8.constData(), 0);
    if (!entry) {
        git_index_free(index);
        return false;
    }

    git_blob *blob = nullptr;
    const int rc = git_blob_lookup(&blob, repo, &entry->id);
    git_index_free(index);
    if (rc != 0 || !blob) {
        return false;
    }

    const char *raw = static_cast<const char *>(git_blob_rawcontent(blob));
    const git_object_size_t sz = git_blob_rawsize(blob);
    if (raw && sz > 0) {
        outBytes = QByteArray(raw, static_cast<int>(sz));
    }

    git_blob_free(blob);
    return true;
}

bool resolveSideBytes(git_repository *repo, LtxGitManager::DiffSide side, const QString &commitOid,
    const QString &relPath, const QByteArray &liveBuffer, QByteArray &outBytes, QString &outLabel)
{
    outBytes.clear();
    switch (side) {
    case LtxGitManager::DiffSide::Empty:
        outLabel = QStringLiteral("Empty");
        return true;

    case LtxGitManager::DiffSide::LiveBuffer:
        outBytes = liveBuffer;
        outLabel = QStringLiteral("Unsaved Buffer");
        return true;

    case LtxGitManager::DiffSide::Workdir: {
        outLabel = QStringLiteral("Working Tree");
        const char *wd = git_repository_workdir(repo);
        if (!wd) {
            return false;
        }

        const QString absPath = QDir(QString::fromUtf8(wd)).filePath(relPath);
        return readFileBytesFromWorkdir(absPath, outBytes);
    }

    case LtxGitManager::DiffSide::Index:
        outLabel = QStringLiteral("Staged (Index)");
        return readBlobFromIndex(repo, relPath, outBytes);

    case LtxGitManager::DiffSide::CommitOid: {
        if (commitOid.isEmpty()) {
            outLabel = QStringLiteral("Empty");
            return true;
        }

        outLabel = commitOid.left(7);
        git_oid oid{};
        if (git_oid_fromstr(&oid, commitOid.toLatin1().constData()) != 0) {
            return false;
        }

        git_commit *commit = nullptr;
        if (git_commit_lookup(&commit, repo, &oid) != 0) {
            return false;
        }

        git_tree *tree = nullptr;
        const int rc = git_commit_tree(&tree, commit);
        git_commit_free(commit);
        if (rc != 0 || !tree) {
            return false;
        }

        const bool ok = readBlobFromTree(repo, tree, relPath, outBytes);
        git_tree_free(tree);
        return ok;
    }
    }

    return false;
}

bool commitHasPathChange(git_repository *repo, git_commit *commit, const QString &relPath)
{
    git_tree *curTree = nullptr;
    if (git_commit_tree(&curTree, commit) != 0) {
        return false;
    }

    git_tree *parentTree = nullptr;
    if (git_commit_parentcount(commit) > 0) {
        git_commit *parent = nullptr;
        if (git_commit_parent(&parent, commit, 0) == 0 && parent) {
            git_commit_tree(&parentTree, parent);
            git_commit_free(parent);
        }
    }

    git_diff_options diffOpts = GIT_DIFF_OPTIONS_INIT;
    StrArrayBuilder paths({relPath});
    diffOpts.pathspec = *paths.get();

    git_diff *diff = nullptr;
    const int rc = git_diff_tree_to_tree(&diff, repo, parentTree, curTree, &diffOpts);
    const size_t numDeltas = (rc == 0 && diff) ? git_diff_num_deltas(diff) : 0;

    if (diff) git_diff_free(diff);
    if (parentTree) git_tree_free(parentTree);
    git_tree_free(curTree);
    return numDeltas > 0;
}

QHash<QString, QStringList> collectDecorations(git_repository *repo)
{
    QHash<QString, QStringList> map;
    git_reference_iterator *it = nullptr;
    if (git_reference_iterator_new(&it, repo) != 0 || !it) {
        return map;
    }

    git_reference *ref = nullptr;
    while (git_reference_next(&ref, it) == 0) {
        if (git_reference_type(ref) == GIT_REFERENCE_DIRECT) {
            const char *fullName = git_reference_name(ref);
            const char *shortName = git_reference_shorthand(ref);
            const git_oid *oid = git_reference_target(ref);
            if (fullName && shortName && oid) {
                const QString full = QString::fromUtf8(fullName);
                const QString label = QString::fromUtf8(shortName);
                if (full.startsWith(QLatin1String("refs/heads/"))) {
                    map[oidToString(oid)].append(label);
                } else if (full.startsWith(QLatin1String("refs/tags/"))) {
                    git_object *peeled = nullptr;
                    if (git_reference_peel(&peeled, ref, GIT_OBJECT_COMMIT) == 0 && peeled) {
                        map[oidToString(git_object_id(peeled))].append(QStringLiteral("tag: ") + label);
                        git_object_free(peeled);
                    } else {
                        map[oidToString(oid)].append(QStringLiteral("tag: ") + label);
                    }
                }
            }
        }

        git_reference_free(ref);
    }

    git_reference_iterator_free(it);
    return map;
}

QString sanitizeTagComponent(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar c : raw.trimmed()) {
        if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_')) {
            out.append(c);
        } else if (c.isSpace() || c == QLatin1Char('/')) {
            if (!out.endsWith(QLatin1Char('-'))) {
                out.append(QLatin1Char('-'));
            }
        }
    }

    while (out.endsWith(QLatin1Char('-'))) {
        out.chop(1);
    }

    return out.isEmpty() ? QStringLiteral("snapshot") : out.left(40);
}

QStringList readGitignoreLines(const QString &workDir, bool *existsOut = nullptr)
{
    const QString path = QDir(workDir).filePath(QStringLiteral(".gitignore"));
    QFile f(path);
    if (!f.exists()) {
        if (existsOut) *existsOut = false;
        return {};
    }

    if (existsOut) *existsOut = true;
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }

    const QString content = QString::fromUtf8(f.readAll());
    QStringList lines = content.split(QLatin1Char('\n'));
    for (QString &l : lines) {
        if (l.endsWith(QLatin1Char('\r'))) {
            l.chop(1);
        }
    }

    while (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }

    return lines;
}

bool writeGitignoreLines(const QString &workDir, const QStringList &lines)
{
    const QString path = QDir(workDir).filePath(QStringLiteral(".gitignore"));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }

    QString content = lines.join(QLatin1Char('\n'));
    if (!content.isEmpty()) {
        content.append(QLatin1Char('\n'));
    }

    f.write(content.toUtf8());
    return f.commit();
}

bool listMatchesAll(const QStringList &lines, const QStringList &targets)
{
    QSet<QString> set;
    for (const QString &l : lines) {
        const QString t = l.trimmed();
        if (!t.isEmpty() && !t.startsWith(QLatin1Char('#'))) {
            set.insert(t);
        }
    }

    for (const QString &target : targets) {
        if (!set.contains(target)) {
            return false;
        }
    }

    return !targets.isEmpty();
}

bool createCommitInternal(git_repository *repo, const QString &message, const QString &tagName, bool allowEmpty,
    QString &outOid, QString &outError)
{
    git_signature *sig = nullptr;
    if (!createSignature(repo, &sig)) {
        outError = QStringLiteral("Failed to construct Git author signature.");
        return false;
    }

    git_index *index = nullptr;
    if (git_repository_index(&index, repo) != 0) {
        git_signature_free(sig);
        outError = lastGitError(-1);
        return false;
    }

    git_oid treeOid{};
    if (git_index_write_tree(&treeOid, index) != 0) {
        git_index_free(index);
        git_signature_free(sig);
        outError = lastGitError(-1);
        return false;
    }

    git_index_free(index);

    git_tree *tree = nullptr;
    if (git_tree_lookup(&tree, repo, &treeOid) != 0) {
        git_signature_free(sig);
        outError = lastGitError(-1);
        return false;
    }

    std::vector<git_commit *> parents;
    if (git_repository_head_unborn(repo) == 0) {
        git_reference *headRef = nullptr;
        if (git_repository_head(&headRef, repo) == 0 && headRef) {
            git_object *headObj = nullptr;
            if (git_reference_peel(&headObj, headRef, GIT_OBJECT_COMMIT) == 0 && headObj) {
                parents.push_back(reinterpret_cast<git_commit *>(headObj));
            }

            git_reference_free(headRef);
        }
    }

    if (git_repository_state(repo) == GIT_REPOSITORY_STATE_MERGE) {
        git_repository_mergehead_foreach(
            repo,
            [](const git_oid *oid, void *payload) -> int {
                auto *ctx = static_cast<QPair<git_repository *, std::vector<git_commit *> *> *>(payload);
                git_commit *c = nullptr;
                if (git_commit_lookup(&c, ctx->first, oid) == 0 && c) {
                    ctx->second->push_back(c);
                }

                return 0;
            },

            new QPair<git_repository *, std::vector<git_commit *> *>(repo, &parents)); // freed below
    }

    // check empty commit vs first parent
    if (!allowEmpty && parents.size() == 1) {
        git_tree *parentTree = nullptr;
        if (git_commit_tree(&parentTree, parents.front()) == 0 && parentTree) {
            git_diff *diff = nullptr;
            const int drc = git_diff_tree_to_tree(&diff, repo, parentTree, tree, nullptr);
            const size_t deltas = (drc == 0 && diff) ? git_diff_num_deltas(diff) : 1;
            if (diff) git_diff_free(diff);
            git_tree_free(parentTree);
            if (deltas == 0) {
                for (git_commit *p : parents) git_commit_free(p);
                git_tree_free(tree);
                git_signature_free(sig);
                outError = QStringLiteral("NO_CHANGES");
                return false;
            }
        }
    }

    std::vector<const git_commit *> constParents(parents.begin(), parents.end());
    git_oid commitOid{};
    const QByteArray msgUtf8 = message.toUtf8();
    const int crc = git_commit_create(
        &commitOid,
        repo,
        "HEAD",
        sig,
        sig,
        "UTF-8",
        msgUtf8.constData(),
        tree,
        constParents.size(),
        constParents.empty() ? nullptr : constParents.data()
    );

    for (git_commit *p : parents) {
        git_commit_free(p);
    }

    git_tree_free(tree);

    if (crc != 0) {
        git_signature_free(sig);
        outError = lastGitError(crc);
        return false;
    }

    outOid = oidToString(&commitOid);

    if (git_repository_state(repo) == GIT_REPOSITORY_STATE_MERGE) {
        git_repository_state_cleanup(repo);
    }

    if (!tagName.trimmed().isEmpty()) {
        git_object *targetObj = nullptr;
        if (git_object_lookup(&targetObj, repo, &commitOid, GIT_OBJECT_COMMIT) == 0 && targetObj) {
            git_oid tagOid{};
            const QByteArray tagUtf8 = tagName.trimmed().toUtf8();
            git_tag_create_lightweight(&tagOid, repo, tagUtf8.constData(), targetObj, 0);
            git_object_free(targetObj);
        }
    }

    git_signature_free(sig);
    return true;
}

}

/*!
    \struct LtxGitRepoInfo
    \inmodule TeXnical
    \brief Holds metadata describing a discovered Git repository.

    This struct captures the normalized working tree and \c .git directory
    paths, current branch or detached \c HEAD state, and any active
    multi-step operation reported by \c libgit2.
*/

/*!
    \struct LtxGitFileStatus
    \inmodule TeXnical
    \brief Describes the index and working tree status of a single file.

    \a relPath holds the path relative to the repository working tree. For
    renamed entries, \a oldRelPath holds the previous path.
*/

/*!
    \struct LtxGitStatusSummary
    \inmodule TeXnical
    \brief Aggregates repository metadata, file statuses, and summary counts.
*/

/*!
    \struct LtxGitCommit
    \inmodule TeXnical
    \brief Represents a commit entry returned by repository history queries.

    \a isSnapshot is \c true when the commit summary begins with
    \c {[Snapshot]}, \c {[Auto-Snapshot]}, or \c {[Auto-Backup]}.
*/

/*!
    \struct LtxGitDiffFileEntry
    \inmodule TeXnical
    \brief Describes a file changed in a commit, including line statistics.
*/

/*!
    \struct LtxGitDiffLine
    \inmodule TeXnical
    \brief Represents a single context, added, or deleted line within a diff hunk.

    \a origin is \c {' '}, \c {'+'}, or \c {'-'}. Line numbers \a oldLine
    and \a newLine are 1-based, or \c -1 when not applicable.
*/

/*!
    \struct LtxGitDiffHunk
    \inmodule TeXnical
    \brief Represents a contiguous diff hunk and its constituent lines.
*/

/*!
    \struct LtxGitDiffResult
    \inmodule TeXnical
    \brief Holds the raw bytes, labels, and parsed hunks for a file comparison.
*/

/*!
    \struct LtxGitBranchInfo
    \inmodule TeXnical
    \brief Describes a local Git branch and whether it is the current \c HEAD.
*/

/*!
    \struct LtxGitTagInfo
    \inmodule TeXnical
    \brief Describes a Git tag and whether it uses the \c {texnical/} snapshot prefix.
*/

/*!
    \struct LtxGitGrepHit
    \inmodule TeXnical
    \brief Describes a single text or regular-expression match in a tracked file.

    \a line0 and \a col0 are 0-based coordinates within \a relPath.
*/

/*!
    \struct LtxGitBisectState
    \inmodule TeXnical
    \brief Tracks the state of an active binary-search bisect session.

    \a remainingOids lists candidate commits ordered from oldest to newest.
*/

/*!
    \class LtxGitManager
    \inmodule TeXnical
    \brief Provides asynchronous, local-only Git operations powered by \c libgit2.

    LtxGitManager serializes repository operations on a single-threaded
    internal worker pool and delivers results back to the owning thread via
    signals. It supports repository discovery and initialization, \c .gitignore
    management, staging and conflict resolution, commits and labeled
    snapshots, history and diff computation, repository grep, branches, tags,
    merging, rebasing, resetting, and interactive bisecting.

    \note LtxGitManager never automatically initializes a repository during
    discovery.
*/

/*!
    \enum LtxGitManager::DiffSide

    This enum specifies the content source used for one side of a diff in
    \l computeDiff().

    \value Empty
           Treats the side as an empty file.
    \value CommitOid
           Reads the file blob from the commit identified by the corresponding OID.
    \value Index
           Reads the staged file blob from the Git index.
    \value Workdir
           Reads the file directly from the working tree on disk.
    \value LiveBuffer
           Uses the in-memory \c liveBuffer argument passed to \l computeDiff().
*/

/*!
    \enum LtxGitManager::ResetMode

    This enum specifies the reset behavior used by \l resetToCommit().

    \value Soft
           Moves \c HEAD only, leaving the index and working tree unchanged.
    \value Mixed
           Moves \c HEAD and resets the index, leaving working tree files unchanged.
    \value Hard
           Moves \c HEAD and resets both the index and the working tree.
*/

/*!
    \enum LtxGitManager::ConflictChoice

    This enum specifies how \l resolveConflict() resolves a conflicted index entry.

    \value Ours
           Writes the \c ours stage to disk and stages the result.
    \value Theirs
           Writes the \c theirs stage to disk and stages the result.
    \value MarkResolved
           Keeps the current working tree content and removes the conflict entry.
*/

/*!
    \fn void LtxGitManager::repositoryChanged(const LtxGitRepoInfo &info)

    This signal is emitted when the active repository or its \c HEAD/state
    metadata changes. \a info contains the updated repository details.
*/

/*!
    \fn void LtxGitManager::statusUpdated(const LtxGitStatusSummary &summary)

    This signal is emitted when a status refresh completes with \a summary.
*/

/*!
    \fn void LtxGitManager::gitignoreLoaded(bool exists, bool ignoresAux, bool ignoresPdf, const QStringList &lines)

    This signal is emitted after reading or updating \c .gitignore. \a exists
    indicates whether the file exists on disk, \a ignoresAux and \a ignoresPdf
    indicate whether the corresponding presets are active, and \a lines holds
    the file contents.
*/

/*!
    \fn void LtxGitManager::historyLoaded(const QList<LtxGitCommit> &commits, int offset, bool hasMore)

    This signal is emitted when a commit history page starting at \a offset
    finishes loading into \a commits. \a hasMore is \c true when additional
    matching commits remain.
*/

/*!
    \fn void LtxGitManager::commitFilesLoaded(const QString &commitOid, const QList<LtxGitDiffFileEntry> &files)

    This signal is emitted when the changed \a files for \a commitOid finish
    loading.
*/

/*!
    \fn void LtxGitManager::fileBlobLoaded(const QString &commitOid, const QString &relPath, const QByteArray &content, bool isBinary)

    This signal is emitted when the blob \a content for \a relPath at
    \a commitOid has been loaded. \a isBinary indicates whether \c libgit2
    classified the blob as binary.
*/

/*!
    \fn void LtxGitManager::diffReady(const LtxGitDiffResult &diff)

    This signal is emitted when \l computeDiff() completes with \a diff.
*/

/*!
    \fn void LtxGitManager::grepFinished(const QList<LtxGitGrepHit> &hits)

    This signal is emitted when \l grepRepository() finishes with matching
    \a hits.
*/

/*!
    \fn void LtxGitManager::refsLoaded(const QList<LtxGitBranchInfo> &branches, const QList<LtxGitTagInfo> &tags)

    This signal is emitted when local \a branches and \a tags finish loading.
*/

/*!
    \fn void LtxGitManager::commitCreated(const QString &oid, const QString &message, bool isAutoSnapshot)

    This signal is emitted after creating a commit with \a oid and \a message.
    \a isAutoSnapshot is \c true for commits produced by \l createAutoSnapshot().
*/

/*!
    \fn void LtxGitManager::workingTreeFilesModified(const QStringList &absFilePaths)

    This signal is emitted when an operation modifies, moves, or deletes the
    files listed in \a absFilePaths on disk.
*/

/*!
    \fn void LtxGitManager::mergeConflictsDetected(const QStringList &conflictedRelPaths)

    This signal is emitted when a merge or rebase stops with unresolved
    conflicts at \a conflictedRelPaths.
*/

/*!
    \fn void LtxGitManager::bisectUpdated(const LtxGitBisectState &state)

    This signal is emitted whenever the active bisect session \a state changes.
*/

/*!
    \fn void LtxGitManager::operationInfo(const QString &message)

    This signal is emitted with a user-facing status \a message after an
    operation completes or is skipped.
*/

/*!
    \fn void LtxGitManager::operationFailed(const QString &errorMessage)

    This signal is emitted with \a errorMessage when a Git operation fails.
*/

/*!
    Constructs an LtxGitManager with the given \a parent.

    Initializes \c libgit2 and configures the internal worker pool to execute
    one operation at a time.
*/
LtxGitManager::LtxGitManager(QObject *parent)
    : QObject(parent)
{
    git_libgit2_init();
    m_pool.setMaxThreadCount(1);
}

/*!
    Destroys the LtxGitManager.

    Requests cancellation of pending background work, waits for the worker
    pool to finish, and shuts down \c libgit2.
*/
LtxGitManager::~LtxGitManager()
{
    m_cancelRequested.store(true, std::memory_order_relaxed);
    m_pool.waitForDone();
    git_libgit2_shutdown();
}

/*!
    Returns the normalized absolute path to the active repository working tree,
    or an empty string if no repository is active.
*/
QString LtxGitManager::repositoryWorkDir() const
{
    return m_workDir;
}

/*!
    Returns the normalized absolute path to the active repository \c .git
    directory, or an empty string if no repository is active.
*/
QString LtxGitManager::repositoryGitDir() const
{
    return m_gitDir;
}

/*!
    Returns \c true if both a working tree path and a \c .git directory path
    are currently set; otherwise returns \c false.
*/
bool LtxGitManager::hasRepository() const
{
    return !m_workDir.isEmpty() && !m_gitDir.isEmpty();
}

QString LtxGitManager::currentWorkDirSafe() const
{
    return m_workDir;
}

void LtxGitManager::setRepositoryPaths(const QString &workDir, const QString &gitDir)
{
    m_workDir = cleanAbsPath(workDir);
    m_gitDir = cleanAbsPath(gitDir);
}

/*!
    Returns the comment header written above managed LaTeX auxiliary ignore
    patterns in \c .gitignore.
*/
QString LtxGitManager::defaultLatexAuxIgnoreHeader()
{
    return QStringLiteral("# [TeXnical] LaTeX build files");
}

/*!
    Returns the list of standard LaTeX build artifact patterns managed by
    \l applyGitignorePreset() and \l loadGitignoreState().
*/
QStringList LtxGitManager::standardLatexAuxPatterns()
{
    return {
        QStringLiteral("*.aux"),
        QStringLiteral("*.log"),
        QStringLiteral("*.fdb_latexmk"),
        QStringLiteral("*.fls"),
        QStringLiteral("*.synctex.gz"),
        QStringLiteral("*.bbl"),
        QStringLiteral("*.bcf"),
        QStringLiteral("*.blg"),
        QStringLiteral("*.run.xml"),
        QStringLiteral("*.out"),
        QStringLiteral("*.toc"),
        QStringLiteral("*.lof"),
        QStringLiteral("*.lot"),
        QStringLiteral("*.nav"),
        QStringLiteral("*.snm"),
        QStringLiteral("*.vrb"),
        QStringLiteral("*.xdv"),
        QStringLiteral("_minted-*/")
    };
}

/*!
    Searches asynchronously for a Git repository associated with \a projectDir
    or \a activeFileDir.

    Discovery checks \a activeFileDir first, then \a projectDir, then parent
    directories upward from either path, and finally immediate non-hidden
    subdirectories of \a projectDir. Emits \l repositoryChanged() with the
    result.
*/
void LtxGitManager::discoverRepository(const QString &projectDir, const QString &activeFileDir)
{
    const QString cleanProj = cleanAbsPath(projectDir);
    const QString cleanFileDir = cleanAbsPath(activeFileDir);

    (void)QtConcurrent::run(&m_pool, [this, cleanProj, cleanFileDir]() {
        if (m_cancelRequested.load(std::memory_order_relaxed)) {
            return;
        }

        git_repository *repo = nullptr;
        QString source = QStringLiteral("none");

        // first prioritize exact folder of opened file
        if (!cleanFileDir.isEmpty() && tryOpenExact(cleanFileDir, &repo)) {
            source = QStringLiteral("active-file");
        }

        // then for the exact project root
        else if (!cleanProj.isEmpty() && tryOpenExact(cleanProj, &repo)) {
            source = QStringLiteral("project-root");
        }

        // after that upward discovery from active file or project root
        else if (!cleanFileDir.isEmpty() && tryDiscoverUpward(cleanFileDir, &repo)) {
            source = QStringLiteral("parent");
        } else if (!cleanProj.isEmpty() && tryDiscoverUpward(cleanProj, &repo)) {
            source = QStringLiteral("parent");
        }

        // or else downward 1-level scan inside projectDir
        else if (!cleanProj.isEmpty()) {
            QDir dir(cleanProj);
            const QFileInfoList subdirs = dir.entryInfoList(
                QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);

            for (const QFileInfo &sub : subdirs) {
                if (sub.fileName().startsWith(QLatin1Char('.'))) {
                    continue;
                }

                if (tryOpenExact(sub.absoluteFilePath(), &repo)) {
                    source = QStringLiteral("child");
                    break;
                }
            }
        }

        LtxGitRepoInfo info;
        if (repo) {
            info = readRepoInfo(repo, source);
            git_repository_free(repo);
        }

        QMetaObject::invokeMethod(this, [this, info]() {
            setRepositoryPaths(info.workDir, info.gitDir);
            emit repositoryChanged(info);
        }, Qt::QueuedConnection);
    });
}

void LtxGitManager::initRepository(const QString &dirPath, const QString &initialBranch, bool createLatexGitignore,
    bool ignorePdf)
{
    const QString cleanDir = cleanAbsPath(dirPath);
    if (cleanDir.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, cleanDir, initialBranch, createLatexGitignore, ignorePdf]() {
        git_repository *repo = nullptr;
        git_repository_init_options opts = GIT_REPOSITORY_INIT_OPTIONS_INIT;
        opts.flags = GIT_REPOSITORY_INIT_MKPATH;
        const QByteArray branchUtf8 = initialBranch.trimmed().toUtf8();
        if (!branchUtf8.isEmpty()) {
            opts.initial_head = branchUtf8.constData();
        }

        const int rc = git_repository_init_ext(&repo, cleanDir.toUtf8().constData(), &opts);
        if (rc != 0 || !repo) {
            const QString err = lastGitError(rc);
            QMetaObject::invokeMethod(this, [this, err]() {
                emit operationFailed(tr("Failed to initialize Git repository: %1").arg(err));
            }, Qt::QueuedConnection);

            return;
        }

        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("project-root"));
        git_repository_free(repo);

        if (createLatexGitignore || ignorePdf) {
            bool exists = false;
            QStringList lines = readGitignoreLines(info.workDir, &exists);
            if (!exists) {
                lines << defaultLatexAuxIgnoreHeader();
            }

            if (createLatexGitignore) {
                for (const QString &p : standardLatexAuxPatterns()) {
                    if (!lines.contains(p)) {
                        lines.append(p);
                    }
                }
            }

            if (ignorePdf && !lines.contains(QStringLiteral("*.pdf"))) {
                lines.append(QStringLiteral("*.pdf"));
            }

            writeGitignoreLines(info.workDir, lines);
        }

        QMetaObject::invokeMethod(this, [this, info]() {
            setRepositoryPaths(info.workDir, info.gitDir);
            emit repositoryChanged(info);
            emit operationInfo(tr("Initialized local Git repository at %1").arg(info.workDir));
        }, Qt::QueuedConnection);
    });
}

/*!
    Clones the local repository at \a localSourceDir into \a destDir without
    using hard links.

    Emits \l repositoryChanged() and \l operationInfo() on success, or
    \l operationFailed() if \a localSourceDir does not exist or cloning fails.
*/
void LtxGitManager::cloneLocalRepository(const QString &localSourceDir, const QString &destDir)
{
    const QString srcClean = cleanAbsPath(localSourceDir);
    const QString dstClean = cleanAbsPath(destDir);
    if (srcClean.isEmpty() || dstClean.isEmpty() || !QFileInfo(srcClean).isDir()) {
        emit operationFailed(tr("Local source repository directory does not exist."));
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, srcClean, dstClean]() {
        git_repository *repo = nullptr;
        git_clone_options opts = GIT_CLONE_OPTIONS_INIT;
        opts.local = GIT_CLONE_LOCAL_NO_LINKS;
        const int rc = git_clone(&repo, srcClean.toUtf8().constData(), dstClean.toUtf8().constData(), &opts);
        if (rc != 0 || !repo) {
            const QString err = lastGitError(rc);
            QMetaObject::invokeMethod(this, [this, err]() {
                emit operationFailed(tr("Local clone failed: %1").arg(err));
            }, Qt::QueuedConnection);

            return;
        }

        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("project-root"));
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, info]() {
            setRepositoryPaths(info.workDir, info.gitDir);
            emit repositoryChanged(info);
            emit operationInfo(tr("Cloned local repository to %1").arg(info.workDir));
        }, Qt::QueuedConnection);
    });
}

/*!
    Reads \c .gitignore from the active working tree asynchronously and emits
    \l gitignoreLoaded().
*/
void LtxGitManager::loadGitignoreState()
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd]() {
        bool exists = false;
        const QStringList lines = readGitignoreLines(wd, &exists);
        const bool ignoresAux = listMatchesAll(lines, standardLatexAuxPatterns());
        const bool ignoresPdf = listMatchesAll(lines, {QStringLiteral("*.pdf")});
        QMetaObject::invokeMethod(this, [this, exists, ignoresAux, ignoresPdf, lines]() {
            emit gitignoreLoaded(exists, ignoresAux, ignoresPdf, lines);
        }, Qt::QueuedConnection);
    });
}

/*!
    Updates \c .gitignore in the active working tree to add or remove the
    standard LaTeX auxiliary patterns according to \a ignoreAux, and to add or
    remove \c {*.pdf} according to \a ignorePdf.

    Emits \l gitignoreLoaded() and \l operationInfo() on success, or
    \l operationFailed() if writing fails.
*/
void LtxGitManager::applyGitignorePreset(bool ignoreAux, bool ignorePdf)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }
    (void)QtConcurrent::run(&m_pool, [this, wd, ignoreAux, ignorePdf]() {
        bool exists = false;
        QStringList lines = readGitignoreLines(wd, &exists);
        const QStringList aux = standardLatexAuxPatterns();

        if (ignoreAux) {
            if (lines.isEmpty()) {
                lines << defaultLatexAuxIgnoreHeader();
            }

            for (const QString &p : aux) {
                if (!lines.contains(p)) {
                    lines.append(p);
                }
            }
        } else {
            for (const QString &p : aux) {
                lines.removeAll(p);
            }

            lines.removeAll(defaultLatexAuxIgnoreHeader());
        }

        if (ignorePdf) {
            if (!lines.contains(QStringLiteral("*.pdf"))) {
                lines.append(QStringLiteral("*.pdf"));
            }
        } else {
            lines.removeAll(QStringLiteral("*.pdf"));
        }

        const bool ok = writeGitignoreLines(wd, lines);
        const bool nowAux = listMatchesAll(lines, aux);
        const bool nowPdf = listMatchesAll(lines, {QStringLiteral("*.pdf")});
        QMetaObject::invokeMethod(this, [this, ok, nowAux, nowPdf, lines]() {
            if (!ok) {
                emit operationFailed(tr("Failed to update .gitignore"));
                return;
            }

            emit gitignoreLoaded(true, nowAux, nowPdf, lines);
            emit operationInfo(tr("Updated .gitignore"));
        }, Qt::QueuedConnection);
    });
}

/*!
    Appends each non-empty, non-duplicate entry in \a patterns to \c .gitignore
    and emits \l gitignoreLoaded() on success or \l operationFailed() on error.
*/
void LtxGitManager::addGitignorePatterns(const QStringList &patterns)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || patterns.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, patterns]() {
        QStringList lines = readGitignoreLines(wd);
        for (const QString &raw : patterns) {
            const QString p = raw.trimmed();
            if (!p.isEmpty() && !lines.contains(p)) {
                lines.append(p);
            }
        }

        const bool ok = writeGitignoreLines(wd, lines);
        const bool nowAux = listMatchesAll(lines, standardLatexAuxPatterns());
        const bool nowPdf = listMatchesAll(lines, {QStringLiteral("*.pdf")});
        QMetaObject::invokeMethod(this, [this, ok, nowAux, nowPdf, lines]() {
            if (!ok) {
                emit operationFailed(tr("Failed to write .gitignore"));
                return;
            }

            emit gitignoreLoaded(true, nowAux, nowPdf, lines);
        }, Qt::QueuedConnection);
    });
}

/*!
    Removes each trimmed entry in \a patterns from \c .gitignore and emits
    \l gitignoreLoaded() on success or \l operationFailed() on error.
*/
void LtxGitManager::removeGitignorePatterns(const QStringList &patterns)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || patterns.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, patterns]() {
        QStringList lines = readGitignoreLines(wd);
        for (const QString &raw : patterns) {
            lines.removeAll(raw.trimmed());
        }

        const bool ok = writeGitignoreLines(wd, lines);
        const bool nowAux = listMatchesAll(lines, standardLatexAuxPatterns());
        const bool nowPdf = listMatchesAll(lines, {QStringLiteral("*.pdf")});
        QMetaObject::invokeMethod(this, [this, ok, nowAux, nowPdf, lines]() {
            if (!ok) {
                emit operationFailed(tr("Failed to update .gitignore"));
                return;
            }

            emit gitignoreLoaded(true, nowAux, nowPdf, lines);
        }, Qt::QueuedConnection);
    });
}

/*!
    Computes the index and working tree status asynchronously and emits
    \l statusUpdated(). If \a includeIgnored is \c true, ignored files are
    included in the summary.
*/
void LtxGitManager::refreshStatus(bool includeIgnored)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, includeIgnored]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            QMetaObject::invokeMethod(this, [this]() {
                emit operationFailed(tr("Could not open Git repository."));
            }, Qt::QueuedConnection);

            return;
        }

        LtxGitStatusSummary summary;
        summary.repo = readRepoInfo(repo, QStringLiteral("active"));

        git_status_options opts = GIT_STATUS_OPTIONS_INIT;
        opts.show = GIT_STATUS_SHOW_INDEX_AND_WORKDIR;
        opts.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED
            | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS
            | GIT_STATUS_OPT_RENAMES_HEAD_TO_INDEX
            | GIT_STATUS_OPT_SORT_CASE_SENSITIVELY;
        if (includeIgnored) {
            opts.flags |= GIT_STATUS_OPT_INCLUDE_IGNORED;
        }

        git_status_list *statusList = nullptr;
        const int rc = git_status_list_new(&statusList, repo, &opts);
        if (rc != 0 || !statusList) {
            const QString err = lastGitError(rc);
            git_repository_free(repo);
            QMetaObject::invokeMethod(this, [this, err]() {
                emit operationFailed(tr("Status failed: %1").arg(err));
            }, Qt::QueuedConnection);

            return;
        }

        const size_t count = git_status_list_entrycount(statusList);
        summary.files.reserve(static_cast<int>(count));

        for (size_t i = 0; i < count; ++i) {
            const git_status_entry *e = git_status_byindex(statusList, i);
            if (!e) {
                continue;
            }

            LtxGitFileStatus fs;
            const unsigned int st = e->status;
            if (e->head_to_index && e->head_to_index->new_file.path) {
                fs.relPath = QString::fromUtf8(e->head_to_index->new_file.path);
                if (e->head_to_index->old_file.path
                    && fs.relPath != QString::fromUtf8(e->head_to_index->old_file.path)) {
                    fs.oldRelPath = QString::fromUtf8(e->head_to_index->old_file.path);
                }
            } else if (e->index_to_workdir && e->index_to_workdir->new_file.path) {
                fs.relPath = QString::fromUtf8(e->index_to_workdir->new_file.path);
                if (e->index_to_workdir->old_file.path
                    && fs.relPath != QString::fromUtf8(e->index_to_workdir->old_file.path)) {
                    fs.oldRelPath = QString::fromUtf8(e->index_to_workdir->old_file.path);
                }
            }

            if (st & GIT_STATUS_CONFLICTED) {
                fs.conflicted = true;
                ++summary.conflictCount;
            }

            if (st & GIT_STATUS_IGNORED) {
                fs.ignored = true;
                fs.worktreeState = QStringLiteral("Ignored");
            }

            if (st & GIT_STATUS_INDEX_NEW) { fs.staged = true; fs.indexState = QStringLiteral("Added"); }
            else if (st & GIT_STATUS_INDEX_MODIFIED) { fs.staged = true; fs.indexState = QStringLiteral("Modified"); }
            else if (st & GIT_STATUS_INDEX_DELETED) { fs.staged = true; fs.indexState = QStringLiteral("Deleted"); }
            else if (st & GIT_STATUS_INDEX_RENAMED) { fs.staged = true; fs.indexState = QStringLiteral("Renamed"); }
            else if (st & GIT_STATUS_INDEX_TYPECHANGE) { fs.staged = true; fs.indexState = QStringLiteral("Typechange"); }

            if (st & GIT_STATUS_WT_NEW) {
                fs.unstaged = true;
                fs.worktreeState = QStringLiteral("Untracked");
                ++summary.untrackedCount;
            } else if (st & GIT_STATUS_WT_MODIFIED) {
                fs.unstaged = true;
                fs.worktreeState = QStringLiteral("Modified");
                ++summary.unstagedCount;
            } else if (st & GIT_STATUS_WT_DELETED) {
                fs.unstaged = true;
                fs.worktreeState = QStringLiteral("Deleted");
                ++summary.unstagedCount;
            } else if (st & GIT_STATUS_WT_RENAMED) {
                fs.unstaged = true;
                fs.worktreeState = QStringLiteral("Renamed");
                ++summary.unstagedCount;
            } else if (st & GIT_STATUS_WT_TYPECHANGE) {
                fs.unstaged = true;
                fs.worktreeState = QStringLiteral("Typechange");
                ++summary.unstagedCount;
            }

            if (fs.staged) {
                ++summary.stagedCount;
            }

            summary.files.append(fs);
        }

        git_status_list_free(statusList);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, summary]() {
            emit statusUpdated(summary);
        }, Qt::QueuedConnection);
    });
}

/*!
    Stages additions, modifications, and deletions for each path in \a relPaths
    relative to the repository root, then refreshes repository status.
*/
void LtxGitManager::stageFiles(const QStringList &relPaths)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || relPaths.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, relPaths]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_index *index = nullptr;
        if (git_repository_index(&index, repo) != 0) {
            git_repository_free(repo);
            return;
        }

        int rc = 0;
        for (const QString &rel : relPaths) {
            const QString abs = QDir(wd).filePath(rel);
            const QByteArray p = rel.toUtf8();
            if (QFileInfo::exists(abs)) {
                rc = git_index_add_bypath(index, p.constData());
            } else {
                rc = git_index_remove_bypath(index, p.constData());
            }

            if (rc != 0) {
                break;
            }
        }

        if (rc == 0) {
            rc = git_index_write(index);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_index_free(index);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to stage files: %1").arg(err));
            } else {
                refreshStatus();
            }
        }, Qt::QueuedConnection);
    });
}

/*!
    Stages all working tree changes, including untracked files and updates to
    tracked files, then refreshes repository status.
*/
void LtxGitManager::stageAll()
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_index *index = nullptr;
        if (git_repository_index(&index, repo) != 0) {
            git_repository_free(repo);
            return;
        }

        StrArrayBuilder allSpec({QStringLiteral("*")});
        int rc = git_index_add_all(index, allSpec.get(), GIT_INDEX_ADD_DEFAULT, nullptr, nullptr);
        if (rc == 0) {
            rc = git_index_update_all(index, allSpec.get(), nullptr, nullptr);
        }

        if (rc == 0) {
            rc = git_index_write(index);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_index_free(index);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to stage all changes: %1").arg(err));
            } else {
                refreshStatus();
            }
        }, Qt::QueuedConnection);
    });
}

/*!
    Removes each path in \a relPaths from the index (or resets it to \c HEAD if
    \c HEAD is born), then refreshes repository status.
*/
void LtxGitManager::unstageFiles(const QStringList &relPaths)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || relPaths.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, relPaths]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        int rc = 0;
        if (git_repository_head_unborn(repo) == 1) {
            git_index *index = nullptr;
            rc = git_repository_index(&index, repo);
            if (rc == 0) {
                for (const QString &rel : relPaths) {
                    git_index_remove_bypath(index, rel.toUtf8().constData());
                }

                rc = git_index_write(index);
                git_index_free(index);
            }
        } else {
            git_reference *headRef = nullptr;
            git_object *headObj = nullptr;
            rc = git_repository_head(&headRef, repo);
            if (rc == 0) {
                rc = git_reference_peel(&headObj, headRef, GIT_OBJECT_COMMIT);
            }

            if (rc == 0 && headObj) {
                StrArrayBuilder paths(relPaths);
                rc = git_reset_default(repo, headObj, paths.get());
            }

            if (headObj) git_object_free(headObj);
            if (headRef) git_reference_free(headRef);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to unstage files: %1").arg(err));
            } else {
                refreshStatus();
            }
        }, Qt::QueuedConnection);
    });
}

/*!
    Restores each path in \a relPaths from \a fromCommitOid, or from \c HEAD
    (or the index if \c HEAD is unborn) when \a fromCommitOid is empty.

    Emits \l workingTreeFilesModified() and \l operationInfo() on success, then
    refreshes repository status.
*/
void LtxGitManager::restoreFiles(const QStringList &relPaths, const QString &fromCommitOid)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || relPaths.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, relPaths, fromCommitOid]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_object *treeish = nullptr;
        int rc = 0;
        if (!fromCommitOid.isEmpty()) {
            git_oid oid{};
            rc = git_oid_fromstr(&oid, fromCommitOid.toLatin1().constData());
            if (rc == 0) {
                rc = git_object_lookup(&treeish, repo, &oid, GIT_OBJECT_COMMIT);
            }
        } else if (git_repository_head_unborn(repo) == 0) {
            git_reference *headRef = nullptr;
            rc = git_repository_head(&headRef, repo);
            if (rc == 0) {
                rc = git_reference_peel(&treeish, headRef, GIT_OBJECT_COMMIT);
            }
            if (headRef) git_reference_free(headRef);
        }

        if (rc == 0) {
            StrArrayBuilder paths(relPaths);
            git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
            opts.checkout_strategy = GIT_CHECKOUT_FORCE | GIT_CHECKOUT_DISABLE_PATHSPEC_MATCH;
            opts.paths = *paths.get();

            if (treeish) {
                rc = git_checkout_tree(repo, treeish, &opts);
            } else {
                rc = git_checkout_index(repo, nullptr, &opts);
            }
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        if (treeish) git_object_free(treeish);
        git_repository_free(repo);

        QStringList absModified;
        if (rc == 0) {
            const QDir dir(wd);
            for (const QString &r : relPaths) {
                absModified.append(cleanAbsPath(dir.filePath(r)));
            }
        }

        QMetaObject::invokeMethod(this, [this, rc, err, absModified]() {
            if (rc != 0) {
                emit operationFailed(tr("Restore failed: %1").arg(err));
                return;
            }

            emit workingTreeFilesModified(absModified);
            emit operationInfo(tr("Restored %1 file(s)").arg(absModified.size()));
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Removes each path in \a relPaths from the Git index. When \a cachedOnly is
    \c false, the corresponding files are also deleted from disk and
    \l workingTreeFilesModified() is emitted.
*/
void LtxGitManager::removeFiles(const QStringList &relPaths, bool cachedOnly)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || relPaths.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, relPaths, cachedOnly]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_index *index = nullptr;
        if (git_repository_index(&index, repo) != 0) {
            git_repository_free(repo);
            return;
        }

        int rc = 0;
        QStringList absRemoved;
        for (const QString &rel : relPaths) {
            rc = git_index_remove_bypath(index, rel.toUtf8().constData());
            if (rc != 0) {
                break;
            }

            if (!cachedOnly) {
                const QString abs = cleanAbsPath(QDir(wd).filePath(rel));
                QFile::remove(abs);
                absRemoved.append(abs);
            }
        }

        if (rc == 0) {
            rc = git_index_write(index);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_index_free(index);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, absRemoved]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to remove file(s) from index: %1").arg(err));
                return;
            }

            if (!absRemoved.isEmpty()) {
                emit workingTreeFilesModified(absRemoved);
            }

            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Moves \a oldRelPath to \a newRelPath on disk, updates the Git index to
    reflect the rename, emits \l workingTreeFilesModified(), and refreshes
    repository status.
*/
void LtxGitManager::moveFile(const QString &oldRelPath, const QString &newRelPath)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || oldRelPath.isEmpty() || newRelPath.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, oldRelPath, newRelPath]() {
        const QDir root(wd);
        const QString absOld = cleanAbsPath(root.filePath(oldRelPath));
        const QString absNew = cleanAbsPath(root.filePath(newRelPath));

        QDir().mkpath(QFileInfo(absNew).absolutePath());
        if (!QFile::rename(absOld, absNew)) {
            QMetaObject::invokeMethod(this, [this, oldRelPath, newRelPath]() {
                emit operationFailed(tr("Could not move '%1' to '%2'").arg(oldRelPath, newRelPath));
            }, Qt::QueuedConnection);

            return;
        }

        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_index *index = nullptr;
        int rc = git_repository_index(&index, repo);
        if (rc == 0) {
            git_index_remove_bypath(index, oldRelPath.toUtf8().constData());
            rc = git_index_add_bypath(index, newRelPath.toUtf8().constData());
            if (rc == 0) {
                rc = git_index_write(index);
            }

            git_index_free(index);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, absOld, absNew]() {
            if (rc != 0) {
                emit operationFailed(tr("Moved on disk, but failed updating Git index: %1").arg(err));
                return;
            }

            emit workingTreeFilesModified({absOld, absNew});
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Resolves the merge conflict at \a relPath according to \a choice, removes
    the conflict entry from the index, updates the index entry, and refreshes
    repository status.
*/
void LtxGitManager::resolveConflict(const QString &relPath, ConflictChoice choice)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || relPath.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, relPath, choice]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_index *index = nullptr;
        if (git_repository_index(&index, repo) != 0) {
            git_repository_free(repo);
            return;
        }

        const QByteArray pathUtf8 = relPath.toUtf8();
        int rc = 0;
        QStringList modified;

        if (choice == ConflictChoice::Ours || choice == ConflictChoice::Theirs) {
            const git_index_entry *ancestor = nullptr;
            const git_index_entry *our = nullptr;
            const git_index_entry *their = nullptr;
            rc = git_index_conflict_get(&ancestor, &our, &their, index, pathUtf8.constData());
            const git_index_entry *picked = (choice == ConflictChoice::Ours) ? our : their;

            if (rc == 0) {
                const QString absPath = cleanAbsPath(QDir(wd).filePath(relPath));
                if (picked) {
                    git_blob *blob = nullptr;
                    rc = git_blob_lookup(&blob, repo, &picked->id);
                    if (rc == 0 && blob) {
                        QSaveFile sf(absPath);
                        if (sf.open(QIODevice::WriteOnly)) {
                            const char *raw = static_cast<const char *>(git_blob_rawcontent(blob));
                            const git_object_size_t sz = git_blob_rawsize(blob);
                            if (raw && sz > 0) {
                                sf.write(raw, static_cast<qint64>(sz));
                            }

                            sf.commit();
                            modified.append(absPath);
                        }

                        git_blob_free(blob);
                    }
                } else {
                    QFile::remove(absPath);
                    modified.append(absPath);
                }
            }
        }

        if (rc == 0) {
            git_index_conflict_remove(index, pathUtf8.constData());
            const QString absPath = cleanAbsPath(QDir(wd).filePath(relPath));
            if (QFileInfo::exists(absPath)) {
                rc = git_index_add_bypath(index, pathUtf8.constData());
            } else {
                rc = git_index_remove_bypath(index, pathUtf8.constData());
            }

            if (rc == 0) {
                rc = git_index_write(index);
            }
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_index_free(index);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, modified]() {
            if (rc != 0) {
                emit operationFailed(tr("Conflict resolution failed: %1").arg(err));
                return;
            }

            if (!modified.isEmpty()) {
                emit workingTreeFilesModified(modified);
            }

            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Creates a commit with \a message. If \a stageAllFirst is \c true, all
    working tree changes are staged first. If \a tagName is non-empty, a
    lightweight tag is created at the new commit. When \a allowEmpty is
    \c false, a single-parent commit with no changes is skipped.

    Emits \l repositoryChanged(), \l commitCreated(), and \l operationInfo() on
    success, and refreshes repository status.
*/
void LtxGitManager::createCommit(const QString &message, bool stageAllFirst, const QString &tagName, bool allowEmpty)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || message.trimmed().isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, message, stageAllFirst, tagName, allowEmpty]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        if (stageAllFirst) {
            git_index *index = nullptr;
            if (git_repository_index(&index, repo) == 0) {
                StrArrayBuilder allSpec({QStringLiteral("*")});
                git_index_add_all(index, allSpec.get(), GIT_INDEX_ADD_DEFAULT, nullptr, nullptr);
                git_index_update_all(index, allSpec.get(), nullptr, nullptr);
                git_index_write(index);
                git_index_free(index);
            }
        }

        QString newOid;
        QString err;
        const bool ok = createCommitInternal(repo, message, tagName, allowEmpty, newOid, err);
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, ok, newOid, message, err, info]() {
            if (!ok) {
                if (err == QLatin1String("NO_CHANGES")) {
                    emit operationInfo(tr("Nothing to commit (working tree clean)"));
                } else {
                    emit operationFailed(tr("Commit failed: %1").arg(err));
                }

                return;
            }

            emit repositoryChanged(info);
            emit commitCreated(newOid, message, false);
            emit operationInfo(tr("Committed %1").arg(newOid.left(7)));
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Stages all changes and creates an empty-allowed commit prefixed with
    \c {[Snapshot]} along with a timestamped lightweight tag under
    \c {texnical/} derived from \a label.
*/
void LtxGitManager::createLabeledSnapshot(const QString &label)
{
    const QString trimmed = label.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString tag = QStringLiteral("texnical/%1-%2").arg(sanitizeTagComponent(trimmed), stamp);
    const QString msg = QStringLiteral("[Snapshot] %1").arg(trimmed);
    createCommit(msg, true, tag, true);
}

/*!
    Stages all changes and creates an \c {[Auto-Snapshot]} commit tagged with
    \a reason if there are changes to record. Skips creation when the index is
    empty on an unborn branch.
*/
void LtxGitManager::createAutoSnapshot(const QString &reason)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, reason]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_index *index = nullptr;
        if (git_repository_index(&index, repo) != 0) {
            git_repository_free(repo);
            return;
        }

        StrArrayBuilder allSpec({QStringLiteral("*")});
        git_index_add_all(index, allSpec.get(), GIT_INDEX_ADD_DEFAULT, nullptr, nullptr);
        git_index_update_all(index, allSpec.get(), nullptr, nullptr);
        git_index_write(index);
        const size_t entryCount = git_index_entrycount(index);
        git_index_free(index);

        // skip auto-snapshot on an unborn empty index
        if (git_repository_head_unborn(repo) == 1 && entryCount == 0) {
            git_repository_free(repo);
            return;
        }

        const QString msg = QStringLiteral("[Auto-Snapshot] %1 (%2)")
            .arg(reason, QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        QString newOid;
        QString err;
        const bool ok = createCommitInternal(repo, msg, QString(), false, newOid, err);
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        git_repository_free(repo);

        if (ok) {
            QMetaObject::invokeMethod(this, [this, info, newOid, msg]() {
                emit repositoryChanged(info);
                emit commitCreated(newOid, msg, true);
                refreshStatus();
            }, Qt::QueuedConnection);
        }
    });
}

/*!
    Loads up to \a limit commits starting at \a offset, ordered topologically
    and by commit time, and emits \l historyLoaded().

    If \a refOrOid is empty, history is walked from \c HEAD; if it is \c {"*"},
    all local branches and tags are included; otherwise it is resolved as a
    commit OID or reference name. Results may be narrowed by \a filterRelPath
    and case-insensitive \a searchText matching the commit message, author
    name, or commit OID prefix.
*/
void LtxGitManager::loadHistory(int offset, int limit, const QString &refOrOid, const QString &filterRelPath,
    const QString &searchText)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, offset, limit, refOrOid, filterRelPath, searchText]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        QList<LtxGitCommit> commits;
        bool hasMore = false;

        if (git_repository_head_unborn(repo) == 1 && refOrOid.isEmpty()) {
            git_repository_free(repo);
            QMetaObject::invokeMethod(this, [this, commits, offset]() {
                emit historyLoaded(commits, offset, false);
            }, Qt::QueuedConnection);

            return;
        }

        const QHash<QString, QStringList> decs = collectDecorations(repo);

        git_revwalk *walk = nullptr;
        if (git_revwalk_new(&walk, repo) != 0) {
            git_repository_free(repo);
            return;
        }

        git_revwalk_sorting(walk, GIT_SORT_TOPOLOGICAL | GIT_SORT_TIME);

        int pushRc = 0;
        if (refOrOid.isEmpty()) {
            pushRc = git_revwalk_push_head(walk);
        } else if (refOrOid == QLatin1String("*")) {
            pushRc = git_revwalk_push_glob(walk, "refs/heads/*");
            git_revwalk_push_glob(walk, "refs/tags/*");
        } else {
            git_oid oid{};
            if (git_oid_fromstr(&oid, refOrOid.toLatin1().constData()) == 0) {
                pushRc = git_revwalk_push(walk, &oid);
            } else {
                pushRc = git_revwalk_push_ref(walk, refOrOid.toUtf8().constData());
            }
        }

        if (pushRc == 0) {
            int matched = 0;
            git_oid oid{};
            const QString trimmedSearch = searchText.trimmed();

            while (git_revwalk_next(&oid, walk) == 0) {
                if (m_cancelRequested.load(std::memory_order_relaxed)) {
                    break;
                }

                git_commit *commit = nullptr;
                if (git_commit_lookup(&commit, repo, &oid) != 0 || !commit) {
                    continue;
                }

                const QString fullMsg = QString::fromUtf8(git_commit_message(commit));
                const QString summary = QString::fromUtf8(git_commit_summary(commit));
                const git_signature *author = git_commit_author(commit);
                const QString authorName = author && author->name ? QString::fromUtf8(author->name) : QString();

                bool keep = true;
                if (!trimmedSearch.isEmpty()) {
                    const QString oidHex = oidToString(&oid);
                    keep = fullMsg.contains(trimmedSearch, Qt::CaseInsensitive)
                        || authorName.contains(trimmedSearch, Qt::CaseInsensitive)
                        || oidHex.startsWith(trimmedSearch, Qt::CaseInsensitive);
                }

                if (keep && !filterRelPath.isEmpty()) {
                    keep = commitHasPathChange(repo, commit, filterRelPath);
                }

                if (keep) {
                    if (matched >= offset) {
                        if (commits.size() >= limit) {
                            hasMore = true;
                            git_commit_free(commit);
                            break;
                        }

                        LtxGitCommit item;
                        item.oid = oidToString(&oid);
                        item.shortOid = item.oid.left(7);
                        item.summary = summary;
                        item.message = fullMsg;
                        item.authorName = authorName;
                        item.authorEmail = author && author->email ? QString::fromUtf8(author->email) : QString();
                        item.timestamp = QDateTime::fromSecsSinceEpoch(git_commit_time(commit));
                        const unsigned int pCount = git_commit_parentcount(commit);
                        for (unsigned int p = 0; p < pCount; ++p) {
                            item.parentOids.append(oidToString(git_commit_parent_id(commit, p)));
                        }

                        item.decorations = decs.value(item.oid);
                        item.isSnapshot = summary.startsWith(QLatin1String("[Snapshot]"))
                            || summary.startsWith(QLatin1String("[Auto-Snapshot]"))
                            || summary.startsWith(QLatin1String("[Auto-Backup]"));
                        commits.append(item);
                    }

                    ++matched;
                }

                git_commit_free(commit);
            }
        }

        git_revwalk_free(walk);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, commits, offset, hasMore]() {
            emit historyLoaded(commits, offset, hasMore);
        }, Qt::QueuedConnection);
    });
}

/*!
    Loads the list of files changed in \a commitOid relative to its first
    parent (or an empty tree for root commits), including rename/copy detection
    and line counts, and emits \l commitFilesLoaded().
*/
void LtxGitManager::loadCommitFiles(const QString &commitOid)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || commitOid.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, commitOid]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        QList<LtxGitDiffFileEntry> files;
        git_oid oid{};
        if (git_oid_fromstr(&oid, commitOid.toLatin1().constData()) == 0) {
            git_commit *commit = nullptr;
            if (git_commit_lookup(&commit, repo, &oid) == 0 && commit) {
                git_tree *newTree = nullptr;
                git_tree *oldTree = nullptr;
                git_commit_tree(&newTree, commit);
                if (git_commit_parentcount(commit) > 0) {
                    git_commit *parent = nullptr;
                    if (git_commit_parent(&parent, commit, 0) == 0 && parent) {
                        git_commit_tree(&oldTree, parent);
                        git_commit_free(parent);
                    }
                }

                git_diff *diff = nullptr;
                if (newTree && git_diff_tree_to_tree(&diff, repo, oldTree, newTree, nullptr) == 0 && diff) {
                    git_diff_find_options findOpts = GIT_DIFF_FIND_OPTIONS_INIT;
                    findOpts.flags = GIT_DIFF_FIND_RENAMES | GIT_DIFF_FIND_COPIES;
                    git_diff_find_similar(diff, &findOpts);

                    const size_t n = git_diff_num_deltas(diff);
                    files.reserve(static_cast<int>(n));
                    for (size_t i = 0; i < n; ++i) {
                        const git_diff_delta *delta = git_diff_get_delta(diff, i);
                        if (!delta) continue;
                        LtxGitDiffFileEntry entry;
                        entry.relPath = delta->new_file.path
                            ? QString::fromUtf8(delta->new_file.path)
                            : QString::fromUtf8(delta->old_file.path);
                        if (delta->old_file.path && delta->new_file.path
                            && qstrcmp(delta->old_file.path, delta->new_file.path) != 0) {
                            entry.oldRelPath = QString::fromUtf8(delta->old_file.path);
                        }

                        entry.status = deltaStatusToString(delta->status);
                        entry.isBinary = (delta->flags & GIT_DIFF_FLAG_BINARY) != 0;

                        git_patch *patch = nullptr;
                        if (git_patch_from_diff(&patch, diff, i) == 0 && patch) {
                            size_t ctx = 0, add = 0, del = 0;
                            git_patch_line_stats(&ctx, &add, &del, patch);
                            entry.additions = static_cast<int>(add);
                            entry.deletions = static_cast<int>(del);
                            git_patch_free(patch);
                        }

                        files.append(entry);
                    }

                    git_diff_free(diff);
                }
                if (oldTree) git_tree_free(oldTree);
                if (newTree) git_tree_free(newTree);
                git_commit_free(commit);
            }
        }

        git_repository_free(repo);
        QMetaObject::invokeMethod(this, [this, commitOid, files]() {
            emit commitFilesLoaded(commitOid, files);
        }, Qt::QueuedConnection);
    });
}

/*!
    Reads the raw content of \a relPath from \a commitOid asynchronously and
    emits \l fileBlobLoaded().
*/
void LtxGitManager::loadFileBlob(const QString &commitOid, const QString &relPath)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || commitOid.isEmpty() || relPath.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, commitOid, relPath]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        QByteArray bytes;
        bool isBinary = false;
        git_oid oid{};
        if (git_oid_fromstr(&oid, commitOid.toLatin1().constData()) == 0) {
            git_commit *commit = nullptr;
            if (git_commit_lookup(&commit, repo, &oid) == 0 && commit) {
                git_tree *tree = nullptr;
                if (git_commit_tree(&tree, commit) == 0 && tree) {
                    readBlobFromTree(repo, tree, relPath, bytes, &isBinary);
                    git_tree_free(tree);
                }

                git_commit_free(commit);
            }
        }

        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, commitOid, relPath, bytes, isBinary]() {
            emit fileBlobLoaded(commitOid, relPath, bytes, isBinary);
        }, Qt::QueuedConnection);
    });
}

/*!
    Computes a unified diff with three context lines for \a relPath between
    \a leftSide (using \a leftCommitOid when applicable) and \a rightSide
    (using \a rightCommitOid when applicable), falling back to \a liveBuffer
    for \l {DiffSide::LiveBuffer}, and emits \l diffReady().
*/
void LtxGitManager::computeDiff(DiffSide leftSide, const QString &leftCommitOid, DiffSide rightSide,
    const QString &rightCommitOid, const QString &relPath, const QByteArray &liveBuffer)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || relPath.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, leftSide, leftCommitOid, rightSide, rightCommitOid, relPath, liveBuffer]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        LtxGitDiffResult result;
        result.relPath = relPath;

        resolveSideBytes(repo, leftSide, leftCommitOid, relPath, liveBuffer, result.leftBytes, result.leftLabel);
        resolveSideBytes(repo, rightSide, rightCommitOid, relPath, liveBuffer, result.rightBytes, result.rightLabel);

        const bool rawBinary = result.leftBytes.left(4096).contains('\0')
            || result.rightBytes.left(4096).contains('\0');
        result.isBinary = rawBinary;

        if (!rawBinary) {
            git_diff_options opts = GIT_DIFF_OPTIONS_INIT;
            opts.context_lines = 3;
            const QByteArray pathUtf8 = relPath.toUtf8();

            auto fileCb = [](const git_diff_delta *delta, float, void *payload) -> int {
                auto *res = static_cast<LtxGitDiffResult *>(payload);
                if (delta && (delta->flags & GIT_DIFF_FLAG_BINARY)) {
                    res->isBinary = true;
                }

                return 0;
            };

            auto binCb = [](const git_diff_delta *, const git_diff_binary *, void *payload) -> int {
                static_cast<LtxGitDiffResult *>(payload)->isBinary = true;
                return 0;
            };

            auto hunkCb = [](const git_diff_delta *, const git_diff_hunk *hunk, void *payload) -> int {
                if (!hunk) return 0;
                auto *res = static_cast<LtxGitDiffResult *>(payload);
                LtxGitDiffHunk h;
                h.oldStart = hunk->old_start;
                h.oldLines = hunk->old_lines;
                h.newStart = hunk->new_start;
                h.newLines = hunk->new_lines;
                h.header = QString::fromUtf8(hunk->header, static_cast<int>(hunk->header_len)).trimmed();
                res->hunks.append(h);
                return 0;
            };

            auto lineCb = [](const git_diff_delta *, const git_diff_hunk *, const git_diff_line *line, void *payload) -> int {
                if (!line) return 0;
                auto *res = static_cast<LtxGitDiffResult *>(payload);
                if (res->hunks.isEmpty()) {
                    return 0;
                }

                if (line->origin != GIT_DIFF_LINE_CONTEXT
                    && line->origin != GIT_DIFF_LINE_ADDITION
                    && line->origin != GIT_DIFF_LINE_DELETION) {
                    return 0;
                }

                LtxGitDiffLine dl;
                dl.origin = line->origin;
                dl.oldLine = line->old_lineno;
                dl.newLine = line->new_lineno;
                dl.text = QString::fromUtf8(line->content, static_cast<int>(line->content_len));
                if (dl.origin == '+') ++res->totalAdditions;
                else if (dl.origin == '-') ++res->totalDeletions;
                res->hunks.last().lines.append(dl);
                return 0;
            };

            git_diff_buffers(
                result.leftBytes.constData(), static_cast<size_t>(result.leftBytes.size()), pathUtf8.constData(),
                result.rightBytes.constData(), static_cast<size_t>(result.rightBytes.size()), pathUtf8.constData(),
                &opts, fileCb, binCb, hunkCb, lineCb, &result);
        }

        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, result]() {
            emit diffReady(result);
        }, Qt::QueuedConnection);
    });
}

/*!
    Searches non-binary blobs (up to 4 MiB each) in \a commitOid, or \c HEAD if
    empty, for \a pattern using \a caseSensitive and \a useRegex matching.

    Stops after collecting 2,000 matches and emits \l grepFinished().
*/
void LtxGitManager::grepRepository(const QString &pattern, const QString &commitOid, bool caseSensitive, bool useRegex)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || pattern.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, pattern, commitOid, caseSensitive, useRegex]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        QList<LtxGitGrepHit> hits;
        git_tree *tree = nullptr;
        if (!commitOid.isEmpty()) {
            git_oid oid{};
            if (git_oid_fromstr(&oid, commitOid.toLatin1().constData()) == 0) {
                git_commit *commit = nullptr;
                if (git_commit_lookup(&commit, repo, &oid) == 0 && commit) {
                    git_commit_tree(&tree, commit);
                    git_commit_free(commit);
                }
            }
        } else if (git_repository_head_unborn(repo) == 0) {
            git_reference *headRef = nullptr;
            if (git_repository_head(&headRef, repo) == 0 && headRef) {
                git_object *obj = nullptr;
                if (git_reference_peel(&obj, headRef, GIT_OBJECT_TREE) == 0 && obj) {
                    tree = reinterpret_cast<git_tree *>(obj);
                }
                git_reference_free(headRef);
            }
        }

        if (tree) {
            struct GrepCtx
            {
                git_repository *repo;
                QString pattern;
                bool caseSensitive;
                bool useRegex;
                QRegularExpression regex;
                QList<LtxGitGrepHit> *hits;
                const std::atomic_bool *cancel;
            };

            GrepCtx ctx{
                repo,
                pattern,
                caseSensitive,
                useRegex,
                useRegex ? QRegularExpression(pattern, caseSensitive ? QRegularExpression::NoPatternOption
                        : QRegularExpression::CaseInsensitiveOption)
                    : QRegularExpression(),
                &hits,
                &m_cancelRequested
            };

            if (!useRegex || ctx.regex.isValid()) {
                auto walkCb = [](const char *root, const git_tree_entry *entry, void *payload) -> int {
                    auto *c = static_cast<GrepCtx *>(payload);
                    if (c->cancel->load(std::memory_order_relaxed) || c->hits->size() >= 2000) {
                        return GIT_EUSER;
                    }

                    if (git_tree_entry_type(entry) != GIT_OBJECT_BLOB) {
                        return 0;
                    }

                    git_blob *blob = nullptr;
                    if (git_blob_lookup(&blob, c->repo, git_tree_entry_id(entry)) != 0 || !blob) {
                        return 0;
                    }

                    if (git_blob_is_binary(blob) || git_blob_rawsize(blob) > 4 * 1024 * 1024) {
                        git_blob_free(blob);
                        return 0;
                    }

                    const QString relPath = QString::fromUtf8(root) + QString::fromUtf8(git_tree_entry_name(entry));
                    const char *raw = static_cast<const char *>(git_blob_rawcontent(blob));
                    const int len = static_cast<int>(git_blob_rawsize(blob));
                    const QString text = QString::fromUtf8(raw, len);
                    git_blob_free(blob);

                    const QStringList lines = text.split(QLatin1Char('\n'));
                    const Qt::CaseSensitivity cs = c->caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;

                    for (int l = 0; l < lines.size(); ++l) {
                        QString lineText = lines.at(l);
                        if (lineText.endsWith(QLatin1Char('\r'))) {
                            lineText.chop(1);
                        }

                        if (c->useRegex) {
                            auto it = c->regex.globalMatch(lineText);
                            while (it.hasNext()) {
                                const auto m = it.next();
                                if (m.capturedLength() <= 0) continue;
                                c->hits->append({relPath, l, static_cast<int>(m.capturedStart()),
                                    static_cast<int>(m.capturedLength()), lineText.trimmed()});
                                if (c->hits->size() >= 2000) return GIT_EUSER;
                            }
                        } else {
                            int from = 0;
                            while (from < lineText.size()) {
                                const int idx = lineText.indexOf(c->pattern, from, cs);
                                if (idx < 0) break;
                                c->hits->append({relPath, l, idx, static_cast<int>(c->pattern.size()), lineText.trimmed()});
                                if (c->hits->size() >= 2000) return GIT_EUSER;
                                from = idx + c->pattern.size();
                            }
                        }
                    }
                    return 0;
                };

                git_tree_walk(tree, GIT_TREEWALK_PRE, walkCb, &ctx);
            }

            git_tree_free(tree);
        }

        git_repository_free(repo);
        QMetaObject::invokeMethod(this, [this, hits]() {
            emit grepFinished(hits);
        }, Qt::QueuedConnection);
    });
}

/*!
    Enumerates all local branches and tags asynchronously and emits
    \l refsLoaded().
*/
void LtxGitManager::loadRefs()
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        QList<LtxGitBranchInfo> branches;
        QList<LtxGitTagInfo> tags;

        git_branch_iterator *bit = nullptr;
        if (git_branch_iterator_new(&bit, repo, GIT_BRANCH_LOCAL) == 0 && bit) {
            git_reference *ref = nullptr;
            git_branch_t type{};
            while (git_branch_next(&ref, &type, bit) == 0) {
                const char *bName = nullptr;
                if (git_branch_name(&bName, ref) == 0 && bName) {
                    LtxGitBranchInfo bi;
                    bi.name = QString::fromUtf8(bName);
                    bi.isCurrent = (git_branch_is_head(ref) == 1);
                    if (const git_oid *oid = git_reference_target(ref)) {
                        bi.targetOid = oidToString(oid);
                    }

                    branches.append(bi);
                }

                git_reference_free(ref);
            }

            git_branch_iterator_free(bit);
        }

        git_strarray tagNames{};
        if (git_tag_list(&tagNames, repo) == 0) {
            for (size_t i = 0; i < tagNames.count; ++i) {
                const QString name = QString::fromUtf8(tagNames.strings[i]);
                const QByteArray fullRef = QByteArrayLiteral("refs/tags/") + tagNames.strings[i];
                git_reference *ref = nullptr;
                if (git_reference_lookup(&ref, repo, fullRef.constData()) == 0 && ref) {
                    LtxGitTagInfo ti;
                    ti.name = name;
                    ti.isSnapshotTag = name.startsWith(QLatin1String("texnical/"));
                    git_object *obj = nullptr;
                    if (git_reference_peel(&obj, ref, GIT_OBJECT_ANY) == 0 && obj) {
                        if (git_object_type(obj) == GIT_OBJECT_TAG) {
                            const git_tag *tagObj = reinterpret_cast<const git_tag *>(obj);
                            ti.targetOid = oidToString(git_tag_target_id(tagObj));
                            if (const char *msg = git_tag_message(tagObj)) {
                                ti.message = QString::fromUtf8(msg).trimmed();
                            }

                        } else {
                            ti.targetOid = oidToString(git_object_id(obj));
                        }

                        git_object_free(obj);
                    }

                    tags.append(ti);
                    git_reference_free(ref);
                }
            }

            git_strarray_dispose(&tagNames);
        }

        git_repository_free(repo);
        QMetaObject::invokeMethod(this, [this, branches, tags]() {
            emit refsLoaded(branches, tags);
        }, Qt::QueuedConnection);
    });
}

/*!
    Creates a local branch named \a branchName pointing to \a startCommitOid,
    or to \c HEAD if empty. If \a switchToIt is \c true, switches to the newly
    created branch; otherwise reloads references.
*/
void LtxGitManager::createBranch(const QString &branchName, const QString &startCommitOid, bool switchToIt)
{
    const QString wd = currentWorkDirSafe();
    const QString trimmed = branchName.trimmed();
    if (wd.isEmpty() || trimmed.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, trimmed, startCommitOid, switchToIt]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_commit *targetCommit = nullptr;
        int rc = 0;
        if (!startCommitOid.isEmpty()) {
            git_oid oid{};
            rc = git_oid_fromstr(&oid, startCommitOid.toLatin1().constData());
            if (rc == 0) {
                rc = git_commit_lookup(&targetCommit, repo, &oid);
            }
        } else {
            git_reference *headRef = nullptr;
            git_object *obj = nullptr;
            rc = git_repository_head(&headRef, repo);
            if (rc == 0) {
                rc = git_reference_peel(&obj, headRef, GIT_OBJECT_COMMIT);
            }

            if (rc == 0 && obj) {
                targetCommit = reinterpret_cast<git_commit *>(obj);
            }

            if (headRef) git_reference_free(headRef);
        }

        git_reference *newBranch = nullptr;
        if (rc == 0 && targetCommit) {
            rc = git_branch_create(&newBranch, repo, trimmed.toUtf8().constData(), targetCommit, 0);
        }

        if (newBranch) git_reference_free(newBranch);
        if (targetCommit) git_commit_free(targetCommit);

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, trimmed, switchToIt]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to create branch '%1': %2").arg(trimmed, err));
                return;
            }

            emit operationInfo(tr("Created branch '%1'").arg(trimmed));
            if (switchToIt) {
                switchBranch(trimmed);
            } else {
                loadRefs();
            }

        }, Qt::QueuedConnection);
    });
}

/*!
    Deletes the local branch \a branchName and reloads references on success.
*/
void LtxGitManager::deleteBranch(const QString &branchName)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || branchName.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, branchName]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_reference *branchRef = nullptr;
        int rc = git_branch_lookup(&branchRef, repo, branchName.toUtf8().constData(), GIT_BRANCH_LOCAL);
        if (rc == 0 && branchRef) {
            rc = git_branch_delete(branchRef);
            git_reference_free(branchRef);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, branchName]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to delete branch '%1': %2").arg(branchName, err));
                return;
            }

            emit operationInfo(tr("Deleted branch '%1'").arg(branchName));
            loadRefs();
        }, Qt::QueuedConnection);
    });
}

/*!
    Renames the local branch \a oldName to \a newName, emits
    \l repositoryChanged() and \l operationInfo(), and reloads references.
*/
void LtxGitManager::renameBranch(const QString &oldName, const QString &newName)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || oldName.isEmpty() || newName.trimmed().isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, oldName, newName]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_reference *branchRef = nullptr;
        git_reference *outRef = nullptr;
        int rc = git_branch_lookup(&branchRef, repo, oldName.toUtf8().constData(), GIT_BRANCH_LOCAL);
        if (rc == 0 && branchRef) {
            rc = git_branch_move(&outRef, branchRef, newName.trimmed().toUtf8().constData(), 0);
        }

        if (outRef) git_reference_free(outRef);
        if (branchRef) git_reference_free(branchRef);
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, info, newName]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to rename branch: %1").arg(err));
                return;
            }

            emit repositoryChanged(info);
            emit operationInfo(tr("Renamed branch to '%1'").arg(newName.trimmed()));
            loadRefs();
        }, Qt::QueuedConnection);
    });
}

/*!
    Checks out the local branch \a branchName and updates \c HEAD. When
    \a force is \c true, a forced checkout is performed; otherwise a safe
    checkout is used. Emits \l repositoryChanged(), reloads references, and
    refreshes status on success.
*/
void LtxGitManager::switchBranch(const QString &branchName, bool force)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || branchName.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, branchName, force]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        const QByteArray fullRef = QByteArrayLiteral("refs/heads/") + branchName.toUtf8();
        git_object *targetTreeObj = nullptr;
        int rc = git_revparse_single(&targetTreeObj, repo, fullRef.constData());
        if (rc == 0 && targetTreeObj) {
            git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
            opts.checkout_strategy = force ? GIT_CHECKOUT_FORCE : GIT_CHECKOUT_SAFE;
            rc = git_checkout_tree(repo, targetTreeObj, &opts);
            if (rc == 0) {
                rc = git_repository_set_head(repo, fullRef.constData());
            }

            git_object_free(targetTreeObj);
        }

        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, info, branchName]() {
            if (rc != 0) {
                emit operationFailed(tr("Could not switch to '%1': %2").arg(branchName, err));
                return;
            }

            emit repositoryChanged(info);
            emit operationInfo(tr("Switched to branch '%1'").arg(branchName));
            loadRefs();
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Creates a tag named \a tagName at \a targetCommitOid (or \c HEAD if empty).
    Creates a lightweight tag when \a annotationMessage is empty, or an
    annotated tag otherwise. Reloads references on success.
*/
void LtxGitManager::createTag(const QString &tagName, const QString &targetCommitOid, const QString &annotationMessage)
{
    const QString wd = currentWorkDirSafe();
    const QString trimmed = tagName.trimmed();
    if (wd.isEmpty() || trimmed.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, trimmed, targetCommitOid, annotationMessage]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_object *targetObj = nullptr;
        int rc = 0;
        if (!targetCommitOid.isEmpty()) {
            git_oid oid{};
            rc = git_oid_fromstr(&oid, targetCommitOid.toLatin1().constData());
            if (rc == 0) {
                rc = git_object_lookup(&targetObj, repo, &oid, GIT_OBJECT_COMMIT);
            }
        } else {
            git_reference *headRef = nullptr;
            rc = git_repository_head(&headRef, repo);
            if (rc == 0) {
                rc = git_reference_peel(&targetObj, headRef, GIT_OBJECT_COMMIT);
            }

            if (headRef) git_reference_free(headRef);
        }

        if (rc == 0 && targetObj) {
            git_oid tagOid{};
            if (annotationMessage.trimmed().isEmpty()) {
                rc = git_tag_create_lightweight(&tagOid, repo, trimmed.toUtf8().constData(), targetObj, 0);
            } else {
                git_signature *sig = nullptr;
                if (createSignature(repo, &sig)) {
                    rc = git_tag_create(&tagOid, repo, trimmed.toUtf8().constData(),
                        targetObj, sig, annotationMessage.toUtf8().constData(), 0);
                    git_signature_free(sig);
                } else {
                    rc = -1;
                }
            }
        }

        if (targetObj) git_object_free(targetObj);
        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, trimmed]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to create tag '%1': %2").arg(trimmed, err));
                return;
            }

            emit operationInfo(tr("Created tag '%1'").arg(trimmed));
            loadRefs();
        }, Qt::QueuedConnection);
    });
}

/*!
    Deletes the tag named \a tagName and reloads references on success.
*/
void LtxGitManager::deleteTag(const QString &tagName)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || tagName.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, tagName]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        const int rc = git_tag_delete(repo, tagName.toUtf8().constData());
        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, tagName]() {
            if (rc != 0) {
                emit operationFailed(tr("Failed to delete tag '%1': %2").arg(tagName, err));
                return;
            }

            emit operationInfo(tr("Deleted tag '%1'").arg(tagName));
            loadRefs();
        }, Qt::QueuedConnection);
    });
}

/*!
    Merges the local branch \a branchName into \c HEAD.

    Performs a fast-forward when possible, creates a merge commit automatically
    when there are no conflicts, or emits \l mergeConflictsDetected() when
    conflicts require manual resolution.
*/
void LtxGitManager::mergeBranch(const QString &branchName)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || branchName.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, branchName]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_reference *theirRef = nullptr;
        git_annotated_commit *theirAnnotated = nullptr;
        int rc = git_branch_lookup(&theirRef, repo, branchName.toUtf8().constData(), GIT_BRANCH_LOCAL);
        if (rc == 0) {
            rc = git_annotated_commit_from_ref(&theirAnnotated, repo, theirRef);
        }

        git_merge_analysis_t analysis = GIT_MERGE_ANALYSIS_NONE;
        git_merge_preference_t pref = GIT_MERGE_PREFERENCE_NONE;
        if (rc == 0) {
            const git_annotated_commit *arr[1] = {theirAnnotated};
            rc = git_merge_analysis(&analysis, &pref, repo, arr, 1);
        }

        QString infoMsg;
        QStringList conflicts;
        bool committed = false;

        if (rc == 0) {
            if (analysis & GIT_MERGE_ANALYSIS_UP_TO_DATE) {
                infoMsg = tr("Already up to date with '%1'.").arg(branchName);
            } else if (analysis & GIT_MERGE_ANALYSIS_FASTFORWARD) {
                const git_oid *targetOid = git_reference_target(theirRef);
                git_object *targetObj = nullptr;
                rc = git_object_lookup(&targetObj, repo, targetOid, GIT_OBJECT_COMMIT);
                if (rc == 0) {
                    git_checkout_options co = GIT_CHECKOUT_OPTIONS_INIT;
                    co.checkout_strategy = GIT_CHECKOUT_SAFE;
                    rc = git_checkout_tree(repo, targetObj, &co);
                    if (rc == 0) {
                        git_reference *headRef = nullptr;
                        git_reference *newHead = nullptr;
                        if (git_repository_head(&headRef, repo) == 0 && headRef) {
                            const QByteArray logMsg = QStringLiteral("merge %1: Fast-forward").arg(branchName).toUtf8();
                            rc = git_reference_set_target(&newHead, headRef, targetOid, logMsg.constData());
                            if (newHead) git_reference_free(newHead);
                            git_reference_free(headRef);
                        }
                    }

                    git_object_free(targetObj);
                }
                if (rc == 0) {
                    infoMsg = tr("Fast-forwarded to '%1'.").arg(branchName);
                }
            } else if (analysis & GIT_MERGE_ANALYSIS_NORMAL) {
                git_merge_options mOpts = GIT_MERGE_OPTIONS_INIT;
                git_checkout_options co = GIT_CHECKOUT_OPTIONS_INIT;
                co.checkout_strategy = GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS;
                const git_annotated_commit *arr[1] = {theirAnnotated};
                rc = git_merge(repo, arr, 1, &mOpts, &co);
                if (rc == 0) {
                    git_index *index = nullptr;
                    if (git_repository_index(&index, repo) == 0) {
                        if (git_index_has_conflicts(index)) {
                            git_index_conflict_iterator *cit = nullptr;
                            if (git_index_conflict_iterator_new(&cit, index) == 0 && cit) {
                                const git_index_entry *anc = nullptr, *our = nullptr, *their = nullptr;
                                while (git_index_conflict_next(&anc, &our, &their, cit) == 0) {
                                    const git_index_entry *any = our ? our : (their ? their : anc);
                                    if (any && any->path) {
                                        conflicts.append(QString::fromUtf8(any->path));
                                    }
                                }

                                git_index_conflict_iterator_free(cit);
                            }
                        } else {
                            QString mergeOid;
                            QString commitErr;
                            const QString msg = QStringLiteral("Merge branch '%1'").arg(branchName);
                            if (createCommitInternal(repo, msg, QString(), true, mergeOid, commitErr)) {
                                committed = true;
                                infoMsg = tr("Merged branch '%1' (%2).").arg(branchName, mergeOid.left(7));
                            } else {
                                rc = -1;
                                infoMsg = commitErr;
                            }
                        }

                        git_index_free(index);
                    }
                }
            }
        }

        const QString err = (rc != 0) ? (infoMsg.isEmpty() ? lastGitError(rc) : infoMsg) : QString();
        LtxGitRepoInfo repoInfo = readRepoInfo(repo, QStringLiteral("active"));
        if (theirAnnotated) git_annotated_commit_free(theirAnnotated);
        if (theirRef) git_reference_free(theirRef);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, infoMsg, conflicts, committed, repoInfo]() {
            emit repositoryChanged(repoInfo);
            if (rc != 0) {
                emit operationFailed(tr("Merge failed: %1").arg(err));
                return;
            }

            if (!conflicts.isEmpty()) {
                emit mergeConflictsDetected(conflicts);
                emit operationInfo(tr("Merge has %1 conflict(s); resolve before committing.").arg(conflicts.size()));
            } else {
                if (committed) {
                    emit commitCreated(repoInfo.headOid, infoMsg, false);
                }

                if (!infoMsg.isEmpty()) {
                    emit operationInfo(infoMsg);
                }
            }

            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Force-checks out \c HEAD and cleans up repository merge state, then emits
    \l repositoryChanged() and refreshes status.
*/
void LtxGitManager::abortMerge()
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
        opts.checkout_strategy = GIT_CHECKOUT_FORCE;
        int rc = git_checkout_head(repo, &opts);
        if (rc == 0) {
            rc = git_repository_state_cleanup(repo);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, info]() {
            emit repositoryChanged(info);
            if (rc != 0) {
                emit operationFailed(tr("Failed to abort merge: %1").arg(err));
                return;
            }

            emit operationInfo(tr("Aborted merge"));
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Resets \c HEAD to \a commitOid using \a mode, then emits
    \l repositoryChanged() and refreshes status.
*/
void LtxGitManager::resetToCommit(const QString &commitOid, ResetMode mode)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || commitOid.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, commitOid, mode]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_oid oid{};
        git_object *targetObj = nullptr;
        int rc = git_oid_fromstr(&oid, commitOid.toLatin1().constData());
        if (rc == 0) {
            rc = git_object_lookup(&targetObj, repo, &oid, GIT_OBJECT_COMMIT);
        }

        if (rc == 0 && targetObj) {
            git_reset_t rType = GIT_RESET_MIXED;
            if (mode == ResetMode::Soft) rType = GIT_RESET_SOFT;
            else if (mode == ResetMode::Hard) rType = GIT_RESET_HARD;

            git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
            opts.checkout_strategy = GIT_CHECKOUT_FORCE;
            rc = git_reset(repo, targetObj, rType, &opts);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        if (targetObj) git_object_free(targetObj);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, info, commitOid]() {
            emit repositoryChanged(info);
            if (rc != 0) {
                emit operationFailed(tr("Reset failed: %1").arg(err));
                return;
            }

            emit operationInfo(tr("Reset HEAD to %1").arg(commitOid.left(7)));
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Rebases the current branch onto the local branch \a upstreamBranch.

    Pauses and emits \l mergeConflictsDetected() if conflicts are encountered;
    otherwise finishes the rebase and refreshes status.
*/
void LtxGitManager::rebaseOnto(const QString &upstreamBranch)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || upstreamBranch.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, upstreamBranch]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_reference *upRef = nullptr;
        git_annotated_commit *upAnnotated = nullptr;
        int rc = git_branch_lookup(&upRef, repo, upstreamBranch.toUtf8().constData(), GIT_BRANCH_LOCAL);
        if (rc == 0) {
            rc = git_annotated_commit_from_ref(&upAnnotated, repo, upRef);
        }

        git_rebase *rebase = nullptr;
        if (rc == 0) {
            git_rebase_options rOpts = GIT_REBASE_OPTIONS_INIT;
            rc = git_rebase_init(&rebase, repo, nullptr, upAnnotated, nullptr, &rOpts);
        }

        QStringList conflicts;
        bool finished = false;
        if (rc == 0 && rebase) {
            git_signature *sig = nullptr;
            if (createSignature(repo, &sig)) {
                git_rebase_operation *op = nullptr;
                while ((rc = git_rebase_next(&op, rebase)) == 0) {
                    git_index *index = nullptr;
                    if (git_repository_index(&index, repo) == 0) {
                        if (git_index_has_conflicts(index)) {
                            git_index_conflict_iterator *cit = nullptr;
                            if (git_index_conflict_iterator_new(&cit, index) == 0 && cit) {
                                const git_index_entry *anc = nullptr, *our = nullptr, *their = nullptr;
                                while (git_index_conflict_next(&anc, &our, &their, cit) == 0) {
                                    const git_index_entry *any = our ? our : (their ? their : anc);
                                    if (any && any->path) {
                                        conflicts.append(QString::fromUtf8(any->path));
                                    }
                                }

                                git_index_conflict_iterator_free(cit);
                            }

                            git_index_free(index);
                            break;
                        }

                        git_index_free(index);
                    }

                    git_oid commitOid{};
                    rc = git_rebase_commit(&commitOid, rebase, nullptr, sig, nullptr, nullptr);
                    if (rc != 0 && rc != GIT_EAPPLIED) {
                        break;
                    }

                    rc = 0;
                }

                if (rc == GIT_ITEROVER && conflicts.isEmpty()) {
                    rc = git_rebase_finish(rebase, sig);
                    if (rc == 0) {
                        finished = true;
                    }
                }

                git_signature_free(sig);
            } else {
                rc = -1;
            }

            git_rebase_free(rebase);
        }

        const QString err = (rc != 0 && rc != GIT_ITEROVER) ? lastGitError(rc) : QString();
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        if (upAnnotated) git_annotated_commit_free(upAnnotated);
        if (upRef) git_reference_free(upRef);
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, finished, conflicts, info, upstreamBranch]() {
            emit repositoryChanged(info);
            if (!conflicts.isEmpty()) {
                emit mergeConflictsDetected(conflicts);
                emit operationInfo(tr("Rebase paused due to %1 conflict(s).").arg(conflicts.size()));
                refreshStatus();
                return;
            }

            if (rc != 0 && !finished) {
                emit operationFailed(tr("Rebase failed: %1").arg(err));
                return;
            }

            emit operationInfo(tr("Rebased onto '%1'").arg(upstreamBranch));
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Commits the current resolved rebase step and continues applying remaining
    operations until the rebase finishes or encounters another conflict.
*/
void LtxGitManager::continueRebase()
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_rebase *rebase = nullptr;
        git_rebase_options rOpts = GIT_REBASE_OPTIONS_INIT;
        int rc = git_rebase_open(&rebase, repo, &rOpts);
        QStringList conflicts;
        bool finished = false;

        if (rc == 0 && rebase) {
            git_signature *sig = nullptr;
            if (createSignature(repo, &sig)) {
                git_oid commitOid{};
                rc = git_rebase_commit(&commitOid, rebase, nullptr, sig, nullptr, nullptr);
                if (rc == 0 || rc == GIT_EAPPLIED) {
                    git_rebase_operation *op = nullptr;
                    while ((rc = git_rebase_next(&op, rebase)) == 0) {
                        git_index *index = nullptr;
                        if (git_repository_index(&index, repo) == 0) {
                            if (git_index_has_conflicts(index)) {
                                git_index_conflict_iterator *cit = nullptr;
                                if (git_index_conflict_iterator_new(&cit, index) == 0 && cit) {
                                    const git_index_entry *anc = nullptr, *our = nullptr, *their = nullptr;
                                    while (git_index_conflict_next(&anc, &our, &their, cit) == 0) {
                                        const git_index_entry *any = our ? our : (their ? their : anc);
                                        if (any && any->path) {
                                            conflicts.append(QString::fromUtf8(any->path));
                                        }
                                    }

                                    git_index_conflict_iterator_free(cit);
                                }

                                git_index_free(index);
                                break;
                            }

                            git_index_free(index);
                        }

                        rc = git_rebase_commit(&commitOid, rebase, nullptr, sig, nullptr, nullptr);
                        if (rc != 0 && rc != GIT_EAPPLIED) {
                            break;
                        }

                        rc = 0;
                    }

                    if (rc == GIT_ITEROVER && conflicts.isEmpty()) {
                        rc = git_rebase_finish(rebase, sig);
                        if (rc == 0) {
                            finished = true;
                        }
                    }
                }

                git_signature_free(sig);
            }

            git_rebase_free(rebase);
        }

        const QString err = (rc != 0 && rc != GIT_ITEROVER) ? lastGitError(rc) : QString();
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, finished, conflicts, info]() {
            emit repositoryChanged(info);
            if (!conflicts.isEmpty()) {
                emit mergeConflictsDetected(conflicts);
                refreshStatus();
                return;
            }

            if (rc != 0 && !finished) {
                emit operationFailed(tr("Continue rebase failed: %1").arg(err));
                return;
            }

            emit operationInfo(tr("Rebase finished"));
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Aborts an in-progress rebase, emits \l repositoryChanged(), and refreshes
    status.
*/
void LtxGitManager::abortRebase()
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        git_rebase *rebase = nullptr;
        git_rebase_options rOpts = GIT_REBASE_OPTIONS_INIT;
        int rc = git_rebase_open(&rebase, repo, &rOpts);
        if (rc == 0 && rebase) {
            rc = git_rebase_abort(rebase);
            git_rebase_free(rebase);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, info]() {
            emit repositoryChanged(info);
            if (rc != 0) {
                emit operationFailed(tr("Abort rebase failed: %1").arg(err));
                return;
            }

            emit operationInfo(tr("Rebase aborted"));
            refreshStatus();
        }, Qt::QueuedConnection);
    });
}

/*!
    Starts a bisect session between \a goodCommitOid and \a badCommitOid,
    checks out the midpoint candidate as a detached \c HEAD, and emits
    \l bisectUpdated().
*/
void LtxGitManager::startBisect(const QString &goodCommitOid, const QString &badCommitOid)
{
    const QString wd = currentWorkDirSafe();
    if (wd.isEmpty() || goodCommitOid.isEmpty() || badCommitOid.isEmpty()) {
        return;
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, goodCommitOid, badCommitOid]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        const LtxGitRepoInfo startInfo = readRepoInfo(repo, QStringLiteral("active"));

        git_oid goodOid{}, badOid{};
        int rc = git_oid_fromstr(&goodOid, goodCommitOid.toLatin1().constData());
        if (rc == 0) {
            rc = git_oid_fromstr(&badOid, badCommitOid.toLatin1().constData());
        }

        QStringList candidateOids;
        if (rc == 0) {
            git_revwalk *walk = nullptr;
            rc = git_revwalk_new(&walk, repo);
            if (rc == 0 && walk) {
                git_revwalk_sorting(walk, GIT_SORT_TOPOLOGICAL | GIT_SORT_REVERSE);
                git_revwalk_push(walk, &badOid);
                git_revwalk_hide(walk, &goodOid);

                git_oid oid{};
                while (git_revwalk_next(&oid, walk) == 0) {
                    candidateOids.append(oidToString(&oid));
                }

                git_revwalk_free(walk);
            }
        }

        LtxGitBisectState state;
        if (rc == 0 && !candidateOids.isEmpty()) {
            state.active = true;
            state.originalBranch = startInfo.currentBranch;
            state.originalHeadOid = startInfo.headOid;
            state.goodOid = goodCommitOid;
            state.badOid = badCommitOid;
            state.remainingOids = candidateOids;

            if (candidateOids.size() == 1) {
                state.finished = true;
                state.culpritOid = candidateOids.first();
                state.currentTestOid = state.culpritOid;
            } else {
                const int mid = candidateOids.size() / 2;
                state.currentTestOid = candidateOids.at(mid);
                state.estimatedSteps = qMax(1, static_cast<int>(std::ceil(std::log2(candidateOids.size()))));
            }

            git_oid testOid{};
            git_object *testObj = nullptr;
            if (git_oid_fromstr(&testOid, state.currentTestOid.toLatin1().constData()) == 0
                && git_object_lookup(&testObj, repo, &testOid, GIT_OBJECT_COMMIT) == 0 && testObj) {
                git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
                opts.checkout_strategy = GIT_CHECKOUT_SAFE;
                rc = git_checkout_tree(repo, testObj, &opts);
                if (rc == 0) {
                    rc = git_repository_set_head_detached(repo, &testOid);
                }

                git_object_free(testObj);
            }
        } else if (rc == 0) {
            rc = -1;
        }

        const QString err = (rc != 0)
            ? (candidateOids.isEmpty() ? tr("No commits found between good and bad revisions.") : lastGitError(rc))
            : QString();
        LtxGitRepoInfo endInfo = readRepoInfo(repo, QStringLiteral("active"));
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, state, endInfo]() {
            if (rc != 0) {
                emit operationFailed(tr("Bisect start failed: %1").arg(err));
                return;
            }

            m_bisectState = state;
            emit repositoryChanged(endInfo);
            emit bisectUpdated(m_bisectState);
        }, Qt::QueuedConnection);
    });
}

/*!
    Marks the currently checked-out bisect candidate as good if \a isGood is
    \c true, or bad otherwise, checks out the next candidate (or identifies
    the culprit commit), and emits \l bisectUpdated().
*/
void LtxGitManager::markBisect(bool isGood)
{
    if (!m_bisectState.active || m_bisectState.finished || m_bisectState.remainingOids.isEmpty()) {
        return;
    }

    const QString wd = currentWorkDirSafe();
    LtxGitBisectState nextState = m_bisectState;
    const int idx = nextState.remainingOids.indexOf(nextState.currentTestOid);
    if (idx < 0) {
        return;
    }

    if (isGood) {
        nextState.goodOid = nextState.currentTestOid;
        nextState.remainingOids = nextState.remainingOids.mid(idx + 1);
    } else {
        nextState.badOid = nextState.currentTestOid;
        nextState.remainingOids = nextState.remainingOids.mid(0, idx + 1);
    }

    if (nextState.remainingOids.isEmpty()) {
        nextState.finished = true;
        nextState.culpritOid = nextState.badOid;
        nextState.currentTestOid = nextState.culpritOid;
    } else if (nextState.remainingOids.size() == 1) {
        nextState.finished = true;
        nextState.culpritOid = nextState.remainingOids.first();
        nextState.currentTestOid = nextState.culpritOid;
        nextState.estimatedSteps = 0;
    } else {
        const int mid = nextState.remainingOids.size() / 2;
        nextState.currentTestOid = nextState.remainingOids.at(mid);
        nextState.estimatedSteps = qMax(1, static_cast<int>(std::ceil(std::log2(nextState.remainingOids.size()))));
    }

    (void)QtConcurrent::run(&m_pool, [this, wd, nextState]() {
        git_repository *repo = nullptr;
        if (!tryOpenExact(wd, &repo)) {
            return;
        }

        int rc = 0;
        git_oid testOid{};
        git_object *testObj = nullptr;
        if (git_oid_fromstr(&testOid, nextState.currentTestOid.toLatin1().constData()) == 0
            && git_object_lookup(&testObj, repo, &testOid, GIT_OBJECT_COMMIT) == 0 && testObj) {
            git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
            opts.checkout_strategy = GIT_CHECKOUT_SAFE;
            rc = git_checkout_tree(repo, testObj, &opts);
            if (rc == 0) {
                rc = git_repository_set_head_detached(repo, &testOid);
            }

            git_object_free(testObj);
        }

        const QString err = (rc != 0) ? lastGitError(rc) : QString();
        LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
        git_repository_free(repo);

        QMetaObject::invokeMethod(this, [this, rc, err, nextState, info]() {
            if (rc != 0) {
                emit operationFailed(tr("Bisect step failed: %1").arg(err));
                return;
            }

            m_bisectState = nextState;
            emit repositoryChanged(info);
            emit bisectUpdated(m_bisectState);
        }, Qt::QueuedConnection);
    });
}

/*!
    Ends the active bisect session and restores the original branch or detached
    \c HEAD commit.
*/
void LtxGitManager::resetBisect()
{
    if (!m_bisectState.active) {
        return;
    }

    const QString branch = m_bisectState.originalBranch;
    const QString headOid = m_bisectState.originalHeadOid;
    m_bisectState = LtxGitBisectState();
    emit bisectUpdated(m_bisectState);

    if (!branch.isEmpty()) {
        switchBranch(branch, true);
    } else if (!headOid.isEmpty()) {
        const QString wd = currentWorkDirSafe();
        (void)QtConcurrent::run(&m_pool, [this, wd, headOid]() {
            git_repository *repo = nullptr;
            if (!tryOpenExact(wd, &repo)) {
                return;
            }

            git_oid oid{};
            git_object *obj = nullptr;
            if (git_oid_fromstr(&oid, headOid.toLatin1().constData()) == 0
                && git_object_lookup(&obj, repo, &oid, GIT_OBJECT_COMMIT) == 0 && obj) {
                git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
                opts.checkout_strategy = GIT_CHECKOUT_FORCE;
                if (git_checkout_tree(repo, obj, &opts) == 0) {
                    git_repository_set_head_detached(repo, &oid);
                }

                git_object_free(obj);
            }

            LtxGitRepoInfo info = readRepoInfo(repo, QStringLiteral("active"));
            git_repository_free(repo);
            QMetaObject::invokeMethod(this, [this, info]() {
                emit repositoryChanged(info);
                refreshStatus();
            }, Qt::QueuedConnection);
        });
    }
}

LTX_END_NAMESPACE
