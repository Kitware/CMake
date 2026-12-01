/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include <string>

#include <QDialog>

#include "cmsys/RegularExpression.hxx"

#include "ui_RegexExplorer.h"

class QString;
class QWidget;

class RegexExplorer
  : public QDialog
  , public Ui::RegexExplorer
{
  Q_OBJECT
public:
  RegexExplorer(QWidget* p);

private:
  void regularExpressionChanged(QString const& text);
  void inputTextChanged();
  void matchNumberChanged(int index);
  void matchAllToggled(bool checked);

  static void setStatusColor(QWidget* widget, bool successful);
  static bool stripEscapes(std::string& regex);

  void clearMatch();

  cmsys::RegularExpression m_regexParser;
  std::string m_text;
  std::string m_regex;
  bool m_matched;
};
