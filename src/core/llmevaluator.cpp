#include "llmevaluator.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QSettings>
#include <QUrl>
#include "utils/fileutils.h"

namespace {

QString endpointConfigPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
           + QStringLiteral("/eval-endpoint.json");
}

const char kConfirmedEndpointKey[] = "Evaluation/ConfirmedEndpoint";

QString endpointOrigin(const EvalEndpoint &endpoint)
{
    return QUrl(endpoint.url).adjusted(QUrl::RemovePath | QUrl::RemoveQuery
                                       | QUrl::RemoveFragment | QUrl::RemoveUserInfo)
        .toString();
}

bool isLoopbackHost(const QString &host)
{
    return host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0
           || QHostAddress(host).isLoopback();
}

} // namespace

LLMEvaluator::LLMEvaluator(QObject *parent) : QObject(parent)
{
    m_networkManager = new QNetworkAccessManager(this);
    // Qt keeps the Authorization header across a redirect, even to another
    // host: a 307 from the endpoint would hand the API key and the selected
    // text to a host the user never confirmed. Redirects are reported, not
    // followed (onReplyFinished).
    m_networkManager->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
}

void LLMEvaluator::evaluate(const QString &text, const EvalEndpoint &endpoint)
{
    cancel();
    m_accumulatedResponse.clear();
    m_currentEndpoint = endpoint;

    const QString urlError = endpointUrlError(endpoint.url);
    if (!urlError.isEmpty()) {
        emit errorOccurred(urlError);
        return;
    }

    QNetworkRequest request(QUrl(endpoint.url));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    m_activeTimeoutMs = requestTimeoutFor(endpoint.url);
    request.setTransferTimeout(m_activeTimeoutMs);

    if (!endpoint.apiKey.isEmpty()) {
        request.setRawHeader("Authorization", ("Bearer " + endpoint.apiKey).toUtf8());
    }

    QJsonObject body;

    if (endpoint.type == EvalEndpoint::Ollama) {
        body["model"] = endpoint.model;
        body["prompt"] = endpoint.systemPrompt + "\n\n" + text;
        body["stream"] = false;
    } else {
        QJsonArray messages;
        QJsonObject sysMsg;
        sysMsg["role"] = "system";
        sysMsg["content"] = endpoint.systemPrompt;
        messages.append(sysMsg);

        QJsonObject userMsg;
        userMsg["role"] = "user";
        userMsg["content"] = text;
        messages.append(userMsg);

        body["model"] = endpoint.model;
        body["messages"] = messages;
    }

    m_currentReply = m_networkManager->post(request, QJsonDocument(body).toJson());
    connect(m_currentReply, &QNetworkReply::finished, this, &LLMEvaluator::onReplyFinished);
    connect(m_currentReply, &QNetworkReply::readyRead, this, &LLMEvaluator::onReadyRead);
}

// abort() emits finished() synchronously. Detach the reply first, so a
// cancelled request is not reported as an error and onReplyFinished cannot
// clear the pointer this function still uses.
void LLMEvaluator::cancel()
{
    QNetworkReply *reply = m_currentReply;
    if (!reply) return;
    m_currentReply = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

void LLMEvaluator::onReadyRead()
{
    if (!m_currentReply) return;
    m_accumulatedResponse += m_currentReply->readAll();
    if (m_accumulatedResponse.size() > m_responseLimit) {
        cancel();
        m_accumulatedResponse.clear();
        emit errorOccurred(tr("The endpoint's reply is larger than %1 MB, so it was discarded.")
                               .arg(m_responseLimit / (1024.0 * 1024.0), 0, 'g', 3));
    }
}

void LLMEvaluator::onReplyFinished()
{
    if (!m_currentReply) return;

    if (m_currentReply->error() != QNetworkReply::NoError) {
        // cancel() disconnects before aborting, so a cancel seen here is the
        // transfer timeout.
        const bool timedOut = m_currentReply->error() == QNetworkReply::OperationCanceledError;
        emit errorOccurred(timedOut ? tr("The endpoint did not answer within %1 seconds.")
                                          .arg(m_activeTimeoutMs / 1000.0)
                                    : m_currentReply->errorString());
        m_currentReply->deleteLater();
        m_currentReply = nullptr;
        return;
    }

    const QUrl redirect = m_currentReply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    if (redirect.isValid()) {
        emit errorOccurred(tr("The endpoint redirected the request to %1, which PrimeEdit does not "
                              "follow. Set the endpoint URL to the final address.")
                               .arg(m_currentReply->url().resolved(redirect).toDisplayString()));
        m_currentReply->deleteLater();
        m_currentReply = nullptr;
        return;
    }

    onReadyRead();  // anything not yet read, under the same cap
    if (!m_currentReply) return;
    QJsonDocument doc = QJsonDocument::fromJson(m_accumulatedResponse);

    QString result;
    if (m_currentEndpoint.type == EvalEndpoint::Ollama) {
        result = doc.object()["response"].toString();
    } else {
        QJsonArray choices = doc.object()["choices"].toArray();
        if (!choices.isEmpty()) {
            result = choices[0].toObject()["message"].toObject()["content"].toString();
        }
    }

    if (result.isEmpty()) {
        result = QString::fromUtf8(m_accumulatedResponse);
    }

    emit resultReady(result.trimmed());

    m_currentReply->deleteLater();
    m_currentReply = nullptr;
}

EvalEndpoint LLMEvaluator::loadEndpoint()
{
    EvalEndpoint endpoint;
    const QString configPath = endpointConfigPath();
    // A key file an older version left group-readable is tightened here.
    FileUtils::tightenPrivateFile(configPath);
    QFile file(configPath);
    if (file.open(QIODevice::ReadOnly)) {
        QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        endpoint.name = obj.value("name").toString("Ollama");
        endpoint.url = obj.value("url").toString("http://localhost:11434/api/generate");
        endpoint.model = obj.value("model").toString("llama3");
        endpoint.apiKey = obj.value("apiKey").toString();
        endpoint.systemPrompt = obj.value("systemPrompt").toString(endpoint.systemPrompt);
        endpoint.type = (obj.value("type").toString() == "openai")
                            ? EvalEndpoint::OpenAICompatible
                            : EvalEndpoint::Ollama;
    }
    return endpoint;
}

void LLMEvaluator::saveEndpoint(const EvalEndpoint &endpoint)
{
    const QString configPath = endpointConfigPath();
    if (!FileUtils::ensurePrivateDir(QFileInfo(configPath).absolutePath())) {
        return;
    }
    QJsonObject obj;
    obj["name"] = endpoint.name;
    obj["url"] = endpoint.url;
    obj["model"] = endpoint.model;
    obj["apiKey"] = endpoint.apiKey;
    obj["systemPrompt"] = endpoint.systemPrompt;
    obj["type"] = (endpoint.type == EvalEndpoint::OpenAICompatible) ? "openai" : "ollama";
    FileUtils::writeFileAtomic(configPath, QJsonDocument(obj).toJson());
}

QString LLMEvaluator::endpointUrlError(const QString &url)
{
    const QUrl parsed(url, QUrl::StrictMode);
    const QString scheme = parsed.scheme().toLower();
    if (!parsed.isValid() || parsed.host().isEmpty()
        || (scheme != QLatin1String("https") && scheme != QLatin1String("http"))) {
        return tr("The endpoint URL \"%1\" is not a valid http or https URL.").arg(url);
    }
    if (scheme == QLatin1String("http") && !isLoopbackHost(parsed.host())) {
        return tr("Refusing to send to %1 over plain http: the text and API key would "
                  "travel unencrypted. Use an https URL (plain http is allowed only for "
                  "localhost, 127.0.0.1 and ::1).").arg(parsed.host());
    }
    return QString();
}

int LLMEvaluator::requestTimeoutFor(const QString &url) const
{
    if (m_requestTimeoutMs > 0) {
        return m_requestTimeoutMs;
    }
    return isLoopbackHost(QUrl(url).host()) ? 300000 : 60000;
}

bool LLMEvaluator::isEndpointConfirmed(const EvalEndpoint &endpoint)
{
    const QString confirmed = QSettings().value(kConfirmedEndpointKey).toString();
    return !confirmed.isEmpty() && confirmed == endpointOrigin(endpoint);
}

void LLMEvaluator::setEndpointConfirmed(const EvalEndpoint &endpoint)
{
    QSettings settings;
    settings.setValue(kConfirmedEndpointKey, endpointOrigin(endpoint));
    settings.sync();
    FileUtils::tightenPrivateFile(settings.fileName());
}
