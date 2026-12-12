// obs-browser の panel/browser-panel.hpp から必要部分のみ (GPL-2.0)。
// 仮想関数の順序は変更しないこと。
#pragma once
#include <QWidget>
#include <string>

class QCefWidget : public QWidget {
protected:
	inline QCefWidget(QWidget *parent) : QWidget(parent) {}

public:
	virtual void setURL(const std::string &url) = 0;
	virtual void setStartupScript(const std::string &script) = 0;
	virtual void allowAllPopups(bool allow) = 0;
	virtual void closeBrowser() = 0;
	virtual void reloadPage() = 0;
	virtual bool zoomPage(int direction) = 0;
	virtual void executeJavaScript(const std::string &script) = 0;
};
