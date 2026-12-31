#include "pluginserveprotocol.h"

#include <gtest/gtest.h>

#include <QJsonDocument>
#include <QJsonObject>

using serveprotocol::LineSplitter;
using serveprotocol::MessageType;
using serveprotocol::Parse;

TEST(ServeProtocolTest, ParsesReady)
{
  const serveprotocol::Message message =
      Parse(R"({"type": "ready", "protocol": 1, "name": "smp", "classes": ["leg", "arm"]})");

  EXPECT_EQ(message.type, MessageType::kReady);
  EXPECT_EQ(message.protocol, 1);
  EXPECT_EQ(message.name, "smp");
  EXPECT_EQ(message.classes, (QStringList{"leg", "arm"}));
}

TEST(ServeProtocolTest, ReadyKeepsUnsupportedProtocolAsSent)
{
  const serveprotocol::Message other = Parse(R"({"type": "ready", "protocol": 2})");
  const serveprotocol::Message missing = Parse(R"({"type": "ready"})");
  const serveprotocol::Message fraction = Parse(R"({"type": "ready", "protocol": 1.5})");
  const serveprotocol::Message text = Parse(R"({"type": "ready", "protocol": "1"})");

  EXPECT_EQ(other.protocol, 2);
  EXPECT_EQ(other.protocol_text, "2");
  EXPECT_EQ(missing.protocol, -1);
  EXPECT_EQ(missing.protocol_text, "(missing)");
  EXPECT_EQ(fraction.protocol, -1);
  EXPECT_EQ(fraction.protocol_text, "1.5 (not an integer)");
  EXPECT_EQ(text.protocol, -1);
  EXPECT_EQ(text.protocol_text, "\"1\" (not an integer)");
}

TEST(ServeProtocolTest, ParsesSuccessResult)
{
  const serveprotocol::Message message =
      Parse(R"({"type": "result", "id": "7", "status": "success", "extra": 1, )"
            R"("detections": [{"class": "leg", "points": [[0.1, 0.2], [0.5, 0.2], [0.5, 0.6]]}]})");

  ASSERT_EQ(message.type, MessageType::kResult);
  EXPECT_EQ(message.result.id, "7");
  EXPECT_TRUE(message.result.success);
  ASSERT_EQ(message.result.detections.size(), 1);
  EXPECT_EQ(message.result.detections[0].toObject().value("class").toString(), "leg");
}

TEST(ServeProtocolTest, ParsesErrorResults)
{
  const serveprotocol::Message error =
      Parse(R"({"type": "result", "id": "7", "status": "error", "message": "cannot read"})");
  const serveprotocol::Message no_message =
      Parse(R"({"type": "result", "id": "8", "status": "weird"})");
  const serveprotocol::Message no_detections =
      Parse(R"({"type": "result", "id": "9", "status": "success"})");

  EXPECT_FALSE(error.result.success);
  EXPECT_EQ(error.result.error, "cannot read");
  EXPECT_FALSE(no_message.result.success);
  EXPECT_EQ(no_message.result.error, "Plugin reported status \"weird\"");
  EXPECT_FALSE(no_detections.result.success);
  EXPECT_EQ(no_detections.result.error, "Plugin result has no detections array");
}

// A numeric id is compared as text, so a plugin echoing 7 for "7" still matches.
TEST(ServeProtocolTest, NumericIdIsReadAsText)
{
  EXPECT_EQ(Parse(R"({"type": "result", "id": 7, "status": "error"})").result.id, "7");
}

TEST(ServeProtocolTest, ClassifiesOtherLines)
{
  EXPECT_EQ(Parse("").type, MessageType::kEmpty);
  EXPECT_EQ(Parse("  \r").type, MessageType::kEmpty);
  EXPECT_EQ(Parse("Loading model...").type, MessageType::kNotJson);
  EXPECT_EQ(Parse("[1, 2]").type, MessageType::kNotJson);
  EXPECT_EQ(Parse(R"({"type": "result", )").type, MessageType::kNotJson);

  const serveprotocol::Message unknown = Parse(R"({"type": "progress", "value": 0.5})");
  EXPECT_EQ(unknown.type, MessageType::kUnknown);
  EXPECT_EQ(unknown.type_name, "progress");
}

TEST(ServeProtocolTest, EncodesRequestsAsSingleLines)
{
  const QString image = QString::fromUtf8("/data/zdj\u0119cie \u00fc.png");
  const QByteArray detect = serveprotocol::DetectRequest("3", image, 320, 240);

  ASSERT_TRUE(detect.endsWith('\n'));
  EXPECT_EQ(detect.count('\n'), 1);
  const QJsonObject object = QJsonDocument::fromJson(detect).object();
  EXPECT_EQ(object.value("type").toString(), "detect");
  EXPECT_EQ(object.value("id").toString(), "3");
  EXPECT_EQ(object.value("image").toString(), image);
  EXPECT_EQ(object.value("width").toInt(), 320);
  EXPECT_EQ(object.value("height").toInt(), 240);

  const QByteArray shutdown = serveprotocol::ShutdownRequest();
  EXPECT_EQ(shutdown.count('\n'), 1);
  EXPECT_EQ(QJsonDocument::fromJson(shutdown).object().value("type").toString(), "shutdown");
}

TEST(ServeProtocolTest, EscapesSpecialCharactersInRequest)
{
  const QString id = "a\nb\"c\\d";
  const QString image = "/data/line\nbreak \"quoted\" back\\slash.png";
  const QByteArray detect = serveprotocol::DetectRequest(id, image, 1, 2);

  ASSERT_TRUE(detect.endsWith('\n'));
  EXPECT_EQ(detect.count('\n'), 1);
  const QJsonObject object = QJsonDocument::fromJson(detect).object();
  EXPECT_EQ(object.value("id").toString(), id);
  EXPECT_EQ(object.value("image").toString(), image);
}

TEST(ServeProtocolTest, ReadyWithIntegralFractionOrNullProtocol)
{
  const serveprotocol::Message integral = Parse(R"({"type": "ready", "protocol": 1.0})");
  const serveprotocol::Message null = Parse(R"({"type": "ready", "protocol": null})");

  EXPECT_EQ(integral.protocol, 1);
  EXPECT_EQ(null.protocol, -1);
  EXPECT_EQ(null.protocol_text, "null (not an integer)");
}

TEST(ServeProtocolTest, ReadyIgnoresClassesThatAreNotAnArray)
{
  const serveprotocol::Message message =
      Parse(R"({"type": "ready", "protocol": 1, "classes": "leg"})");

  EXPECT_EQ(message.type, MessageType::kReady);
  EXPECT_TRUE(message.classes.isEmpty());
}

TEST(ServeProtocolTest, ResultWithoutIdOrWithDetectionsObject)
{
  const serveprotocol::Message no_id =
      Parse(R"({"type": "result", "status": "success", "detections": []})");
  const serveprotocol::Message object_detections =
      Parse(R"({"type": "result", "id": "4", "status": "success", "detections": {}})");

  EXPECT_TRUE(no_id.result.id.isEmpty());
  EXPECT_TRUE(no_id.result.success);
  EXPECT_FALSE(object_detections.result.success);
  EXPECT_EQ(object_detections.result.error, "Plugin result has no detections array");
}

TEST(LineSplitterTest, JoinsChunksIntoLines)
{
  LineSplitter lines(100);
  QByteArray line;
  lines.Append("first\nsec");
  ASSERT_TRUE(lines.Next(&line));
  EXPECT_EQ(line, "first");
  EXPECT_FALSE(lines.Next(&line));

  lines.Append("ond\n\nthird");
  ASSERT_TRUE(lines.Next(&line));
  EXPECT_EQ(line, "second");
  ASSERT_TRUE(lines.Next(&line));
  EXPECT_EQ(line, "");
  EXPECT_FALSE(lines.Next(&line));
  EXPECT_FALSE(lines.Overflowed());
  EXPECT_EQ(lines.TakeRemainder(), "third");
  EXPECT_FALSE(lines.Next(&line));
}

TEST(LineSplitterTest, ReportsOverlongUnfinishedLine)
{
  LineSplitter lines(4);
  QByteArray line;
  lines.Append("abcd");
  EXPECT_FALSE(lines.Overflowed());
  lines.Append("e");
  EXPECT_FALSE(lines.Next(&line));
  EXPECT_TRUE(lines.Overflowed());
}

TEST(LineSplitterTest, ReportsOverlongFinishedLine)
{
  LineSplitter lines(4);
  QByteArray line;
  lines.Append("ok\nabcdef\nnext\n");
  ASSERT_TRUE(lines.Next(&line));
  EXPECT_EQ(line, "ok");
  EXPECT_FALSE(lines.Next(&line));
  EXPECT_TRUE(lines.Overflowed());

  lines.Clear();
  EXPECT_FALSE(lines.Overflowed());
  EXPECT_FALSE(lines.Next(&line));
}

// Reading can go on after an overlong line: it is taken in parts of the maximum length, and the
// lines after it are not lost.
TEST(LineSplitterTest, TakesOverlongLineInParts)
{
  LineSplitter lines(4);
  QByteArray line;
  lines.Append("abcdefghij\nnext\n");
  EXPECT_FALSE(lines.Next(&line));
  ASSERT_TRUE(lines.Overflowed());
  EXPECT_EQ(lines.TakeOverlongPart(), "abcd");
  EXPECT_TRUE(lines.Overflowed());
  EXPECT_EQ(lines.TakeOverlongPart(), "efgh");
  EXPECT_FALSE(lines.Overflowed());
  ASSERT_TRUE(lines.Next(&line));
  EXPECT_EQ(line, "ij");
  ASSERT_TRUE(lines.Next(&line));
  EXPECT_EQ(line, "next");
  EXPECT_FALSE(lines.Next(&line));
}

TEST(ServeProtocolTest, PromptsAreOptional)
{
  EXPECT_FALSE(Parse(R"({"type": "ready", "protocol": 1})").prompts);
  EXPECT_FALSE(Parse(R"({"type": "ready", "protocol": 1, "prompts": "yes"})").prompts);
  EXPECT_TRUE(Parse(R"({"type": "ready", "protocol": 1, "prompts": true})").prompts);

  const auto request = [](const QJsonObject& prompt)
  {
    return QJsonDocument::fromJson(serveprotocol::DetectRequest("1", "a.png", 1, 1, prompt))
        .object();
  };
  EXPECT_FALSE(request({}).contains("prompt"));
  const QJsonObject prompt{{"points", QJsonArray{QJsonArray{0.5, 0.25, 1}}}};
  EXPECT_EQ(request(prompt).value("prompt").toObject(), prompt);
}
