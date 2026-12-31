#ifndef PLUGINSERVEPROTOCOL_H
#define PLUGINSERVEPROTOCOL_H

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

// Messages of the plugin serve protocol, version 1 (docs/plugins.md, "Serve Mode"):
// JSON objects, one per `\n`-terminated UTF-8 line. Encoding and decoding
// only; the process and the order of messages are handled by
// QProcessPluginServeSession (pluginservesession.h).

// The plugin's answer to one detect request.
struct PluginServeResult
{
  QString id;
  bool success = false;
  QJsonArray detections;  // Each as in one-shot output (`class`, `points`, ...).
  QString error;          // Why `success` is false (the plugin's message or a format error).
};

namespace serveprotocol
{

constexpr int kVersion = 1;
// A longer stdout line is a protocol error (bounded memory).
constexpr qsizetype kMaxLineBytes = 16 * 1024 * 1024;

enum class MessageType
{
  kEmpty,    // Blank line.
  kNotJson,  // Not a JSON object (e.g. a library printing to stdout).
  kReady,
  kResult,
  kUnknown,  // A JSON object with another `type` (ignored for forward compatibility).
};

struct Message
{
  MessageType type = MessageType::kEmpty;
  QString type_name;  // The `type` field as sent.

  // kReady
  int protocol = -1;  // -1 when missing or not an integer.
  // As sent, for error messages: "(missing)" when absent, with " (not an integer)" appended when
  // it is not an integer.
  QString protocol_text;
  QString name;
  QStringList classes;
  bool prompts = false;  // The plugin answers requests with a prompt.

  // kResult
  PluginServeResult result;
};

// Decodes one plugin stdout line (without the newline).
Message Parse(const QByteArray& line);

// Requests from PolySeg, each one line including the newline. A non-empty `prompt` (points or a
// box, docs/plugins.md, "Prompts") asks for the one object it marks.
QByteArray DetectRequest(const QString& id, const QString& image_path, int width, int height,
                         const QJsonObject& prompt = {});
QByteArray ShutdownRequest();

// Splits a byte stream into lines without keeping more than `max_line_bytes`
// of an unfinished line.
class LineSplitter
{
 public:
  explicit LineSplitter(qsizetype max_line_bytes) : max_line_bytes_(max_line_bytes) {}

  void Append(const QByteArray& bytes) { buffer_.append(bytes); }
  // Takes the next complete line (without `\n`); false when there is none or
  // the next line is too long (see Overflowed()).
  bool Next(QByteArray* line);
  // True when the next line is longer than `max_line_bytes`, finished or not.
  bool Overflowed() const;
  // After an overflow: takes the first `max_line_bytes` of the overlong line;
  // the rest of it stays as the start of the next line.
  QByteArray TakeOverlongPart();
  // Takes the unfinished rest.
  QByteArray TakeRemainder();
  void Clear();

 private:
  qsizetype max_line_bytes_;
  QByteArray buffer_;
  qsizetype start_ = 0;  // Start of the next line in `buffer_`.
};

}  // namespace serveprotocol

#endif  // PLUGINSERVEPROTOCOL_H
