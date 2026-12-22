#ifndef LTXCWLDATABASE_H
#define LTXCWLDATABASE_H

#include <QByteArray>
#include <QHash>
#include <QSet>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxCwlDatabase
{
public:
    enum ScopeFlag
    {
        ScopeNone    = 0x0,
        ScopeMath    = 0x1,
        ScopeText    = 0x2,
        ScopeTabular = 0x4,
        ScopeOther   = 0x8
    };
    Q_DECLARE_FLAGS(ScopeFlags, ScopeFlag)

    enum RoleFlag
    {
        RoleNone      = 0x00,
        RoleRef       = 0x01,
        RoleLabel     = 0x02,
        RoleCite      = 0x04,
        RolePackage   = 0x08,
        RoleInclude   = 0x10,
        RoleGraphics  = 0x20,
        RoleBib       = 0x40,
        RoleUrl       = 0x80
    };
    Q_DECLARE_FLAGS(RoleFlags, RoleFlag)

    static LtxCwlDatabase &instance();

public:
    ScopeFlags commandScope(const QByteArray &cmd) const;
    RoleFlags commandRoles(const QByteArray &cmd) const;
    bool isKnownCommand(const QByteArray &cmd) const;
    bool isVerbatimEnvironment(const QByteArray &envName) const;
    bool isMathEnvironment(const QByteArray &envName) const;

    const QStringList &allCommands() const { return m_allCommands; }
    const QStringList &allEnvironments() const { return m_allEnvironments; }
    QStringList commandSignatures(const QString &cmd) const { return m_commandSignatures[cmd]; }
    bool isUnusualCommand(const QString &cmd) const { return m_unusualCommands.contains(cmd); }
    bool isCoreCommand(const QString &cmd) const { return m_coreCommands.contains(cmd); }
    QString commandDoc(const QString &cmd) const { return m_commandDocs.value(cmd); }
    QStringList commandPackages(const QString &cmd) const { return m_commandPackages.value(cmd); }

private:
    LtxCwlDatabase();
    void load();

private:
    bool m_loaded = false;
    QHash<QByteArray, ScopeFlags> m_commandScopes;
    QHash<QByteArray, RoleFlags> m_commandRoles;
    QSet<QByteArray> m_verbatimEnvs;
    QSet<QByteArray> m_mathEnvs;

    QStringList m_allCommands;
    QStringList m_allEnvironments;
    QHash<QString, QStringList> m_commandSignatures;
    QSet<QString> m_unusualCommands;
    QSet<QString> m_coreCommands;
    QHash<QString, QString> m_commandDocs;
    QHash<QString, QStringList> m_commandPackages;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(LtxCwlDatabase::ScopeFlags)
Q_DECLARE_OPERATORS_FOR_FLAGS(LtxCwlDatabase::RoleFlags)

LTX_END_NAMESPACE

#endif // LTXCWLDATABASE_H
