// data.yaml written for training plugins (PS-944): quoting of class names and
// class ids with gaps.

#include <gtest/gtest.h>

#include <QColor>

#include "projectconfig.h"
#include "trainingdataset.h"

using trainingdataset::DataYaml;
using trainingdataset::YamlQuote;

namespace
{

ProjectClass MakeClass(int id, const QString& name)
{
  ProjectClass cls{};
  cls.id = id;
  cls.index = id;
  cls.name = name;
  cls.color = Qt::red;
  return cls;
}

}  // namespace

TEST(TrainingDatasetTest, YamlQuoteKeepsPrintableText)
{
  EXPECT_EQ(YamlQuote(""), "\"\"");
  EXPECT_EQ(YamlQuote("leg"), "\"leg\"");
  // YAML indicators are plain text inside double quotes.
  EXPECT_EQ(YamlQuote("a: b # c"), "\"a: b # c\"");
  EXPECT_EQ(YamlQuote("- leg"), "\"- leg\"");
  EXPECT_EQ(YamlQuote("'single' [x] {y} & * ! | > % @ `"),
            "\"'single' [x] {y} & * ! | > % @ `\"");
  EXPECT_EQ(YamlQuote("yes"), "\"yes\"");
  EXPECT_EQ(YamlQuote("null"), "\"null\"");
  EXPECT_EQ(YamlQuote("007"), "\"007\"");
  EXPECT_EQ(YamlQuote(" padded "), "\" padded \"");
  EXPECT_EQ(YamlQuote(QString::fromUtf8("kończyna dolna \xE2\x80\x93 \xF0\x9F\xA6\xB5")),
            QString::fromUtf8("\"kończyna dolna \xE2\x80\x93 \xF0\x9F\xA6\xB5\""));
}

TEST(TrainingDatasetTest, YamlQuoteEscapesSpecialCharacters)
{
  EXPECT_EQ(YamlQuote("say \"hi\""), "\"say \\\"hi\\\"\"");
  EXPECT_EQ(YamlQuote("C:\\data\\"), "\"C:\\\\data\\\\\"");
  EXPECT_EQ(YamlQuote("a\tb\nc\rd"), "\"a\\tb\\nc\\rd\"");
  EXPECT_EQ(YamlQuote(QString(QChar(0)) + "x"), "\"\\0x\"");
  EXPECT_EQ(YamlQuote(QString(QChar(0x1B))), "\"\\x1b\"");
  EXPECT_EQ(YamlQuote(QString(QChar(0x7F))), "\"\\x7f\"");
  EXPECT_EQ(YamlQuote(QString(QChar(0x85))), "\"\\N\"");
  EXPECT_EQ(YamlQuote(QString(QChar(0x2028)) + QChar(0x2029)), "\"\\L\\P\"");
  EXPECT_EQ(YamlQuote(QString(QChar(0xFEFF))), "\"\\ufeff\"");
  EXPECT_EQ(YamlQuote(QString(QChar(0xA0))), QString("\"") + QChar(0xA0) + "\"");
}

TEST(TrainingDatasetTest, DataYamlQuotesPathAndNames)
{
  const QByteArray yaml = DataYaml("/data/my \"project\"", {MakeClass(0, "left: leg #1")});

  EXPECT_EQ(yaml,
            "# Dataset Configuration\n"
            "path: \"/data/my \\\"project\\\"\"\n"
            "train: splits/train.txt\n"
            "val: splits/val.txt\n"
            "test: splits/test.txt\n\n"
            "# Classes (label class ids; ids without a class are named _unused_<id>)\n"
            "names:\n"
            "  0: \"left: leg #1\"\n"
            "\n# Number of classes (highest class id + 1)\n"
            "nc: 1\n");
}

// Label files keep the project's ids, so a removed class leaves its id unused.
TEST(TrainingDatasetTest, DataYamlFillsClassIdGaps)
{
  const QByteArray yaml = DataYaml("/p", {MakeClass(3, "foot"), MakeClass(0, "leg")});

  EXPECT_TRUE(yaml.contains("names:\n"
                            "  0: \"leg\"\n"
                            "  1: \"_unused_1\"\n"
                            "  2: \"_unused_2\"\n"
                            "  3: \"foot\"\n"));
  EXPECT_TRUE(yaml.endsWith("nc: 4\n"));
}

// YOLO-style trainers stop on an empty val split; test is optional.
TEST(TrainingDatasetTest, DataYamlEmptySplitsFallBackToTrain)
{
  trainingdataset::SplitPresence splits;
  splits.val = false;
  splits.test = false;
  EXPECT_TRUE(DataYaml("/p", {}, splits)
                  .contains("train: splits/train.txt\n"
                            "val: splits/train.txt  # no validation images\n\n"
                            "# Classes"));

  splits.val = true;
  const QByteArray yaml = DataYaml("/p", {}, splits);
  EXPECT_TRUE(yaml.contains("val: splits/val.txt\n\n# Classes"));
  EXPECT_FALSE(yaml.contains("test:"));
}

TEST(TrainingDatasetTest, DataYamlWithoutClasses)
{
  const QByteArray yaml = DataYaml("/p", {});

  EXPECT_TRUE(yaml.contains("names: {}\n"));
  EXPECT_TRUE(yaml.endsWith("nc: 0\n"));
}
