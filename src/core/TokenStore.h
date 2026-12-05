#pragma once

#include <QObject>
#include <QString>
#include <functional>

namespace wcx {

// The optional WorldCodex API token, kept in the OS credential store (Secret Service/KWallet on
// Linux, Keychain on macOS, Credential Manager on Windows). Never written to disk by the app.
class TokenStore : public QObject {
    Q_OBJECT
public:
    static TokenStore &instance();

    void load(); // reads the token once at startup; emits loaded()
    bool isLoaded() const { return m_loaded; }
    const QString &token() const { return m_token; }
    bool hasToken() const { return !m_token.isEmpty(); }

    // done(ok, errorMessage)
    void setToken(const QString &token, const std::function<void(bool, QString)> &done = {});
    void clear(const std::function<void(bool, QString)> &done = {});

signals:
    void loaded();
    void changed();
    void error(const QString &message);

private:
    TokenStore() = default;
    QString m_token;
    bool m_loaded = false;
};

} // namespace wcx
