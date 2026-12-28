// New Project dialog validation (PS-533). Runs offscreen.

#include "newprojectdialog.h"

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace
{

class NewProjectDialogTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    name_edit_ = dialog_.findChild<QLineEdit*>("projectNameEdit");
    location_edit_ = dialog_.findChild<QLineEdit*>("projectLocationEdit");
    name_error_ = dialog_.findChild<QLabel*>("projectNameError");
    location_error_ = dialog_.findChild<QLabel*>("projectLocationError");
    create_ = dialog_.findChild<QPushButton*>("createProjectButton");
    ASSERT_NE(name_edit_, nullptr);
    ASSERT_NE(location_edit_, nullptr);
    ASSERT_NE(name_error_, nullptr);
    ASSERT_NE(location_error_, nullptr);
    ASSERT_NE(create_, nullptr);
    dialog_.show();
  }

  void Submit(const QString& name, const QString& location)
  {
    name_edit_->setText(name);
    location_edit_->setText(location);
    QTest::mouseClick(create_, Qt::LeftButton);
  }

  QTemporaryDir root_;
  NewProjectDialog dialog_;
  QLineEdit* name_edit_ = nullptr;
  QLineEdit* location_edit_ = nullptr;
  QLabel* name_error_ = nullptr;
  QLabel* location_error_ = nullptr;
  QPushButton* create_ = nullptr;
};

}  // namespace

TEST_F(NewProjectDialogTest, ValidInputClosesDialog)
{
  Submit(" ProjectB ", root_.path() + " ");

  EXPECT_EQ(dialog_.result(), QDialog::Accepted);
  EXPECT_FALSE(dialog_.isVisible());
  EXPECT_EQ(dialog_.Name(), "ProjectB");
  EXPECT_EQ(dialog_.Location(), root_.path());
}

TEST_F(NewProjectDialogTest, MissingLocationKeepsDialogOpenWithValues)
{
  const QString missing = root_.path() + "/missing";

  Submit("ProjectB", missing);

  EXPECT_TRUE(dialog_.isVisible());
  EXPECT_NE(dialog_.result(), QDialog::Accepted);
  EXPECT_EQ(name_edit_->text(), "ProjectB");
  EXPECT_EQ(location_edit_->text(), missing);
  EXPECT_FALSE(location_error_->isHidden());
  EXPECT_TRUE(location_error_->text().contains("does not exist"));
  EXPECT_TRUE(name_error_->isHidden());
  EXPECT_FALSE(QDir(missing).exists());
}

TEST_F(NewProjectDialogTest, InvalidNameShowsErrorAtName)
{
  Submit("a/b", root_.path());

  EXPECT_TRUE(dialog_.isVisible());
  EXPECT_EQ(name_edit_->text(), "a/b");
  EXPECT_FALSE(name_error_->isHidden());
  EXPECT_TRUE(name_error_->text().contains("path separators"));
  EXPECT_TRUE(location_error_->isHidden());
}

TEST_F(NewProjectDialogTest, ExistingProjectShowsErrorAtName)
{
  ASSERT_TRUE(QDir().mkpath(root_.path() + "/ProjectB"));

  Submit("ProjectB", root_.path());

  EXPECT_TRUE(dialog_.isVisible());
  EXPECT_FALSE(name_error_->isHidden());
}

TEST_F(NewProjectDialogTest, EditingFieldHidesItsErrorAndRetrySucceeds)
{
  Submit("a/b", root_.path());
  ASSERT_FALSE(name_error_->isHidden());

  name_edit_->selectAll();
  QTest::keyClicks(name_edit_, "ProjectB");
  EXPECT_TRUE(name_error_->isHidden());

  QTest::mouseClick(create_, Qt::LeftButton);
  EXPECT_EQ(dialog_.result(), QDialog::Accepted);
  EXPECT_FALSE(dialog_.isVisible());
}

TEST_F(NewProjectDialogTest, ShowsNameAndLocationErrorsAtOnce)
{
  Submit("a/b", root_.path() + "/missing");

  EXPECT_TRUE(dialog_.isVisible());
  EXPECT_FALSE(name_error_->isHidden());
  EXPECT_FALSE(location_error_->isHidden());
  EXPECT_TRUE(name_error_->text().contains("path separators"));
  EXPECT_TRUE(location_error_->text().contains("does not exist"));
}

TEST_F(NewProjectDialogTest, TypingNewLocationHidesAlreadyExistsError)
{
  ASSERT_TRUE(QDir().mkpath(root_.path() + "/ProjectB"));
  Submit("ProjectB", root_.path());
  ASSERT_FALSE(name_error_->isHidden());

  QTest::keyClicks(location_edit_, "/sub");

  EXPECT_TRUE(name_error_->isHidden());
}

// A name error that is not about the location stays when the location changes.
TEST_F(NewProjectDialogTest, TypingNewLocationKeepsInvalidNameError)
{
  Submit("a/b", root_.path());
  ASSERT_FALSE(name_error_->isHidden());

  QTest::keyClicks(location_edit_, "/sub");

  EXPECT_FALSE(name_error_->isHidden());
}

int main(int argc, char** argv)
{
  QStandardPaths::setTestModeEnabled(true);
  QApplication app(argc, argv);
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
