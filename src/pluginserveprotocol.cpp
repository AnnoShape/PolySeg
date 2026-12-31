#include "pluginserveprotocol.h"

#include <QJsonDocument>
#include <QJsonValue>
#include <QVariant>

#include <limits>

namespace serveprotocol
{

namespace
{

void ParseReady(const QJsonObject& object, Message* message)
{
  const QJsonValue protocol = object.value("protocol");
  constexpr int kNotInteger = std::numeric_limits<int>::min();
  const int number = protocol.toInt(kNotInteger);
  message->protocol = number == kNotInteger ? -1 : number;
  if (protocol.isUndefined())
  {
    message->protocol_text = "(missing)";
  }
  else if (number == kNotInteger)
  {
    // A string "1" or a fraction: say why it is refused
    QString sent = protocol.toVariant().toString();
    if (protocol.isString())
    {
      sent = "\"" + protocol.toString() + "\"";
    }
    else if (protocol.isNull())
    {
      sent = "null";
    }
    message->protocol_text = sent + " (not an integer)";
  }
  else
  {
    message->protocol_text = QString::number(number);
  }
  message->name = object.value("name").toString();
  message->prompts = object.value("prompts").toBool();
  for (const QJsonValue& value : object.value("classes").toArray())
  {
    message->classes.append(value.toString());
  }
}

PluginServeResult ParseResult(const QJsonObject& object)
{
  PluginServeResult result;
  result.id = object.value("id").toVariant().toString();
  const QString status = object.value("status").toString();
  const QJsonValue detections = object.value("detections");
  if (status == "success" && detections.isArray())
  {
    result.success = true;
    result.detections = detections.toArray();
  }
  else if (status == "success")
  {
    result.error = "Plugin result has no detections array";
  }
  else
  {
    result.error = object.value("message").toString();
    if (result.error.isEmpty())
    {
      result.error = QString("Plugin reported status \"%1\"").arg(status);
    }
  }
  return result;
}

}  // namespace

Message Parse(const QByteArray& line)
{
  Message message;
  const QByteArray trimmed = line.trimmed();
  if (trimmed.isEmpty())
  {
    return message;
  }
  const QJsonDocument document = QJsonDocument::fromJson(trimmed);
  if (!document.isObject())
  {
    message.type = MessageType::kNotJson;
    return message;
  }
  const QJsonObject object = document.object();
  message.type_name = object.value("type").toString();
  if (message.type_name == "ready")
  {
    message.type = MessageType::kReady;
    ParseReady(object, &message);
  }
  else if (message.type_name == "result")
  {
    message.type = MessageType::kResult;
    message.result = ParseResult(object);
  }
  else
  {
    message.type = MessageType::kUnknown;
  }
  return message;
}

QByteArray DetectRequest(const QString& id, const QString& image_path, int width, int height,
                         const QJsonObject& prompt)
{
  QJsonObject request{
      {"type", "detect"}, {"id", id}, {"image", image_path}, {"width", width}, {"height", height}};
  if (!prompt.isEmpty())
    request.insert("prompt", prompt);
  return QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
}

QByteArray ShutdownRequest()
{
  return QByteArrayLiteral("{\"type\":\"shutdown\"}\n");
}

bool LineSplitter::Next(QByteArray* line)
{
  const qsizetype newline = buffer_.indexOf('\n', start_);
  if (newline < 0 || newline - start_ > max_line_bytes_)
  {
    // Keep only the unfinished line
    buffer_.remove(0, start_);
    start_ = 0;
    return false;
  }
  *line = buffer_.mid(start_, newline - start_);
  start_ = newline + 1;
  return true;
}

bool LineSplitter::Overflowed() const
{
  const qsizetype newline = buffer_.indexOf('\n', start_);
  const qsizetype end = newline < 0 ? buffer_.size() : newline;
  return end - start_ > max_line_bytes_;
}

QByteArray LineSplitter::TakeOverlongPart()
{
  const QByteArray part = buffer_.mid(start_, max_line_bytes_);
  start_ += part.size();
  return part;
}

QByteArray LineSplitter::TakeRemainder()
{
  const QByteArray rest = buffer_.mid(start_);
  Clear();
  return rest;
}

void LineSplitter::Clear()
{
  buffer_.clear();
  start_ = 0;
}

}  // namespace serveprotocol
