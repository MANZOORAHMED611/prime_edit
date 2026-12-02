#ifndef LLMEVALUATOR_H
#define LLMEVALUATOR_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>

struct EvalEndpoint {
    QString name = "Ollama";
    QString url = "http://localhost:11434/api/generate";
    QString model = "llama3";
    QString apiKey;
    QString systemPrompt = "You are a helpful editor. Improve the following text. Return only the improved text, no explanations.";
    enum Type { Ollama, OpenAICompatible } type = Ollama;
};

class LLMEvaluator : public QObject
{
    Q_OBJECT
public:
    explicit LLMEvaluator(QObject *parent = nullptr);

    void evaluate(const QString &text, const EvalEndpoint &endpoint);
    void cancel();
    // A request with no data for this long fails with a clear error (C4):
    // 60 s for a remote endpoint, 5 min for a loopback one, where a local
    // model may compute a whole answer before sending a byte. A positive
    // setRequestTimeout() overrides both (tests).
    Q_INVOKABLE void setRequestTimeout(int ms) { m_requestTimeoutMs = ms; }
    Q_INVOKABLE int requestTimeoutFor(const QString &url) const;
    // A reply larger than this is discarded with an error rather than
    // buffered without end. A positive value overrides the default (tests).
    static constexpr qint64 kMaxResponseBytes = 8 * 1024 * 1024;
    Q_INVOKABLE void setResponseLimit(qint64 bytes) { m_responseLimit = bytes > 0 ? bytes : kMaxResponseBytes; }

    static EvalEndpoint loadEndpoint();
    // Written atomically at 0600 in a 0700 directory: the file holds the key.
    static void saveEndpoint(const EvalEndpoint &endpoint);
    // Empty when the text and key may be sent to `url`; otherwise why not.
    // https is required, except plain http to localhost, 127.0.0.1 or ::1.
    static QString endpointUrlError(const QString &url);
    // The user agreed once to send selections to this endpoint's origin
    // (scheme, host, port). Stored in QSettings under
    // Evaluation/ConfirmedEndpoint; absent means not confirmed.
    static bool isEndpointConfirmed(const EvalEndpoint &endpoint);
    static void setEndpointConfirmed(const EvalEndpoint &endpoint);

signals:
    void resultReady(const QString &result);
    void errorOccurred(const QString &error);

private slots:
    void onReplyFinished();
    void onReadyRead();

private:
    QNetworkAccessManager *m_networkManager;
    QNetworkReply *m_currentReply = nullptr;
    // Raw bytes, decoded once the reply is complete: a network read can end
    // inside a UTF-8 sequence.
    QByteArray m_accumulatedResponse;
    qint64 m_responseLimit = kMaxResponseBytes;
    EvalEndpoint m_currentEndpoint;
    int m_requestTimeoutMs = 0;     // 0: by endpoint, see requestTimeoutFor()
    int m_activeTimeoutMs = 0;      // the timeout of the request in flight
};

#endif // LLMEVALUATOR_H
