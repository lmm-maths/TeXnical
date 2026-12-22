#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <editor/LtxCwlDatabase>

LTX_NAMESPACE

/*!
    \class LtxCwlDatabase
    \inmodule TeXnical
    \brief The LtxCwlDatabase class provides a read-only singleton database of
    LaTeX command scopes, roles, signatures, packages, environments, and hover
    documentation.

    Data is loaded lazily from embedded JSON resources (\c :/docs/out_cwl.json
    and \c :/docs/out_docs.json), supplemented with built-in math/verbatim
    environment sets and fallback prose documentation for core commands.

    \sa LtxLatexLexer, LtxCwlApis, LtxCommandRefDialog
*/

/*!
    Returns the global LtxCwlDatabase instance.
*/
LtxCwlDatabase &LtxCwlDatabase::instance()
{
    static LtxCwlDatabase db;
    return db;
}

LtxCwlDatabase::LtxCwlDatabase()
{
    load();
}

void LtxCwlDatabase::load()
{
    if (m_loaded) {
        return;
    }
    m_loaded = true;

    // built-in verbatim & math environments
    m_verbatimEnvs = {
        "verbatim", "verbatim*", "lstlisting", "minted",
        "comment", "filecontents", "filecontents*"
    };

    m_mathEnvs = {
        "math", "displaymath", "equation", "equation*",
        "align", "align*", "alignat", "alignat*",
        "flalign", "flalign*", "gather", "gather*",
        "multline", "multline*", "eqnarray", "eqnarray*",
        "split", "cases", "dcases", "rcases",
        "matrix", "pmatrix", "bmatrix", "Bmatrix", "vmatrix", "Vmatrix",
        "smallmatrix", "array"
    };

    QFile file(":/docs/out_cwl.json");
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return;
    }

    const QJsonObject root = doc.object();

    // parse commands
    const QJsonObject commands = root.value("commands").toObject();
    m_commandScopes.reserve(commands.size());
    m_commandRoles.reserve(commands.size() / 4);

    for (auto it = commands.constBegin(); it != commands.constEnd(); ++it) {
        const QByteArray cmd = it.key().toUtf8();
        const QJsonObject obj = it.value().toObject();

        ScopeFlags scope = ScopeNone;
        const QJsonArray scopeArr = obj.value("scope").toArray();
        for (const QJsonValue &val : scopeArr) {
            const QString s = val.toString();
            if (s == "math") {
                scope |= ScopeMath;
            } else if (s == "text") {
                scope |= ScopeText;
            } else if (s == "tabular" || s == "tabbing") {
                scope |= ScopeTabular;
            } else {
                scope |= ScopeOther;
            }
        }

        m_commandScopes.insert(cmd, scope);

        RoleFlags roles = RoleNone;
        const QJsonArray roleArr = obj.value("roles").toArray();
        for (const QJsonValue &val : roleArr) {
            const QString r = val.toString();
            if (r == "ref") {
                roles |= RoleRef;
            } else if (r == "label") {
                roles |= RoleLabel;
            } else if (r == "cite") {
                roles |= RoleCite;
            } else if (r == "package") {
                roles |= RolePackage;
            } else if (r == "include") {
                roles |= RoleInclude;
            } else if (r == "graphics") {
                roles |= RoleGraphics;
            } else if (r == "bib") {
                roles |= RoleBib;
            } else if (r == "url") {
                roles |= RoleUrl;
            }
        }

        if (roles != RoleNone) {
            m_commandRoles.insert(cmd, roles);
        }

        static const QSet<QString> kCorePackages = {
            QStringLiteral("latex-document"), QStringLiteral("latex-dev"),
            QStringLiteral("latex-2e"),       QStringLiteral("latex-base"),
            QStringLiteral("latex"),          QStringLiteral("latex-math"),
            QStringLiteral("latex-l2tabu"),   QStringLiteral("amsmath"),
            QStringLiteral("amssymb"),        QStringLiteral("mathtools"),
            QStringLiteral("graphicx"),       QStringLiteral("hyperref"),
            QStringLiteral("xcolor"),         QStringLiteral("geometry"),
            QStringLiteral("enumitem"),       QStringLiteral("booktabs"),
            QStringLiteral("tikz"),           QStringLiteral("listings"),
            QStringLiteral("amsthm")
        };

        const QJsonArray pkgArr = obj.value(QLatin1String("packages")).toArray();
        for (const QJsonValue &pv : pkgArr) {
            if (kCorePackages.contains(pv.toString())) {
                m_coreCommands.insert(QString(cmd));
                break;
            }
        }

        const QString cmdName = QString(cmd);
        m_allCommands.append(cmdName);
        if (obj.value(QLatin1String("unusual")).toBool()) {
            m_unusualCommands.insert(cmdName);
        }

        QStringList sigs;
        const QJsonArray sigArr = obj.value(QLatin1String("signatures")).toArray();
        for (const QJsonValue &v : sigArr) {
            sigs.append(v.toString());
        }

        if (sigs.isEmpty()) {
            sigs.append(cmdName);
        }

        m_commandSignatures.insert(cmdName, sigs);

        QStringList pkgs;
        for (const QJsonValue &pv : pkgArr) {
            const QString pkg = pv.toString();
            pkgs.append(pkg);
            if (kCorePackages.contains(pkg)) {
                m_coreCommands.insert(cmdName);
            }
        }

        if (!pkgs.isEmpty()) {
            m_commandPackages.insert(cmdName, pkgs);
        }
    }

    // parse verbatim environments from .cwl
    const QJsonObject envs = root.value("environments").toObject();
    for (auto it = envs.constBegin(); it != envs.constEnd(); ++it) {
        if (it.value().toObject().value("verbatim").toBool(false)) {
            m_verbatimEnvs.insert(it.key().toUtf8());
        }
    }

    static const QStringList kPriorityEnvs = {
        QStringLiteral("document"), QStringLiteral("equation"), QStringLiteral("equation*"),
        QStringLiteral("align"), QStringLiteral("align*"), QStringLiteral("gather"),
        QStringLiteral("gather*"), QStringLiteral("cases"), QStringLiteral("itemize"),
        QStringLiteral("enumerate"), QStringLiteral("description"), QStringLiteral("figure"),
        QStringLiteral("figure*"), QStringLiteral("table"), QStringLiteral("table*"),
        QStringLiteral("tabular"), QStringLiteral("minipage"), QStringLiteral("center"),
        QStringLiteral("abstract"), QStringLiteral("verbatim"), QStringLiteral("lstlisting"),
        QStringLiteral("frame"), QStringLiteral("theorem"), QStringLiteral("lemma"),
        QStringLiteral("proof"), QStringLiteral("definition"), QStringLiteral("tikzpicture")
    };

    QSet<QString> seenEnvs;
    QStringList orderedEnvs;
    for (const QString &pe : kPriorityEnvs) {
        if (envs.contains(pe) || pe == QLatin1String("document")) {
            orderedEnvs.append(pe);
            seenEnvs.insert(pe);
        }
    }

    QStringList restEnvs;
    for (auto it = envs.constBegin(); it != envs.constEnd(); ++it) {
        if (!seenEnvs.contains(it.key())) {
            restEnvs.append(it.key());
        }
    }

    restEnvs.sort(Qt::CaseInsensitive);
    m_allEnvironments = orderedEnvs + restEnvs;

    std::sort(m_allCommands.begin(), m_allCommands.end(), [this](const QString &a, const QString &b) {
        const bool ca = m_coreCommands.contains(a);
        const bool cb = m_coreCommands.contains(b);
        if (ca != cb) {
            return ca;
        }

        const bool ua = m_unusualCommands.contains(a);
        const bool ub = m_unusualCommands.contains(b);
        if (ua != ub) {
            return !ua;
        }

        const bool sa = a.endsWith(QLatin1Char('*'));
        const bool sb = b.endsWith(QLatin1Char('*'));
        if (sa != sb) {
            return !sa;
        }

        return a.compare(b, Qt::CaseInsensitive) < 0;
    });

    QFile docsFile(":/docs/out_docs.json");
    if (docsFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument docsDoc = QJsonDocument::fromJson(docsFile.readAll());
        if (docsDoc.isObject()) {
            const QJsonObject docsObj = docsDoc.object();
            m_commandDocs.reserve(docsObj.size());
            const QString badAlphBleed = QStringLiteral("Print the value of <var class=\"var\">counter</var> in "
                "lowercase letters");
            for (auto it = docsObj.constBegin(); it != docsObj.constEnd(); ++it) {
                const QString key = it.key();
                const QString val = it.value().toString();
                if (key != QLatin1String("\\alph") && key != QLatin1String("\\Alph")
                    && val.contains(badAlphBleed)) {
                    continue;
                }

                m_commandDocs.insert(key, val);
            }
        }
    }

    static const QHash<QString, QString> kFallbackDocs = {
        {QStringLiteral("\\documentclass"),   QStringLiteral("<p>Select the document class (e.g., <code>article</code>,"
            " <code>report</code>, <code>book</code>).</p>")},
        {QStringLiteral("\\usepackage"),      QStringLiteral("<p>Load one or more LaTeX packages with optional "
            "settings.</p>")},
        {QStringLiteral("\\RequirePackage"),  QStringLiteral("<p>Load a package inside a class or style file.</p>")},
        {QStringLiteral("\\newcommand"),      QStringLiteral("<p>Define a new LaTeX command (errors if already "
            "defined).</p>")},
        {QStringLiteral("\\renewcommand"),    QStringLiteral("<p>Redefine an existing LaTeX command.</p>")},
        {QStringLiteral("\\providecommand"),  QStringLiteral("<p>Define a command only if it does not already "
            "exist.</p>")},
        {QStringLiteral("\\chapter"),         QStringLiteral("<p>Start a new chapter (available in <code>book</code> "
            "and <code>report</code> classes).</p>")},
        {QStringLiteral("\\section"),         QStringLiteral("<p>Start a numbered section.</p>")},
        {QStringLiteral("\\subsection"),      QStringLiteral("<p>Start a numbered subsection.</p>")},
        {QStringLiteral("\\subsubsection"),   QStringLiteral("<p>Start a numbered subsubsection.</p>")},
        {QStringLiteral("\\footnote"),        QStringLiteral("<p>Insert a footnote at the bottom of the current "
            "page.</p>")},
        {QStringLiteral("\\includegraphics"), QStringLiteral("<p>Insert an external image (from the "
            "<code>graphicx</code> package).</p>")},
        {QStringLiteral("\\input"),           QStringLiteral("<p>Insert the contents of another <code>.tex</code> file "
            "inline.</p>")},
        {QStringLiteral("\\include"),         QStringLiteral("<p>Start a new page and include a <code>.tex</code> "
            "chapter file.</p>")},
        {QStringLiteral("\\label"),           QStringLiteral("<p>Assign a cross-reference label to the current section,"
            " figure, table, or equation.</p>")},
        {QStringLiteral("\\ref"),             QStringLiteral("<p>Insert the number of a referenced "
            "<code>\\label</code>.</p>")},
        {QStringLiteral("\\cite"),            QStringLiteral("<p>Insert a bibliography citation by key.</p>")}
    };

    for (auto it = kFallbackDocs.constBegin(); it != kFallbackDocs.constEnd(); ++it) {
        if (!m_commandDocs.contains(it.key())) {
            m_commandDocs.insert(it.key(), it.value());
        }
    }
}

/*!
    Returns the editing scope flags for \a cmd, or \c ScopeNone if unknown.
*/
LtxCwlDatabase::ScopeFlags LtxCwlDatabase::commandScope(const QByteArray &cmd) const
{
    return m_commandScopes.value(cmd, ScopeNone);
}

/*!
    Returns the semantic role flags for \a cmd, or \c RoleNone if unknown or
    untagged.
*/
LtxCwlDatabase::RoleFlags LtxCwlDatabase::commandRoles(const QByteArray &cmd) const
{
    return m_commandRoles.value(cmd, RoleNone);
}

/*!
    Returns \c true if \a cmd is present in the command scope table; otherwise
    returns \c false.
*/
bool LtxCwlDatabase::isKnownCommand(const QByteArray &cmd) const
{
    return m_commandScopes.contains(cmd);
}

/*!
    Returns \c true if \a envName is treated as a verbatim or raw-content
    environment; otherwise returns \c false.
*/
bool LtxCwlDatabase::isVerbatimEnvironment(const QByteArray &envName) const
{
    return m_verbatimEnvs.contains(envName);
}

/*!
    Returns \c true if \a envName is a recognized LaTeX math environment;
    otherwise returns \c false.
*/
bool LtxCwlDatabase::isMathEnvironment(const QByteArray &envName) const
{
    return m_mathEnvs.contains(envName);
}

LTX_END_NAMESPACE
