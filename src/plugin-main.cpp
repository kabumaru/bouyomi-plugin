// 17LIVE公式プラグインのコメントドックに監視スクリプトを注入し、棒読みちゃんへ転送する
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <plugin-support.h>

#include <QAction>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <string>

#include "qcef-widget.hpp"
#include "watcher-js.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

static QPointer<QTimer> timer;
static bool enabled = true;
static bool readName = true;
static int port = 50080;
static bool gift = true;
static bool poke = true;
static bool like = true;
static bool yell = true;
static bool join = true;
static bool share = true;
static bool trEn = true;
static bool trZh = true;
static bool trKo = true;
static QString trUrl;
static bool useVolume = false; // false なら棒読みちゃん側の音量に従う
static int volume = 50;

static QSettings settings()
{
	return QSettings("obs-17live-bouyomi", "settings");
}

// Google Apps Script のウェブアプリURLだけを許可する(この文字列はスクリプトに埋め込まれる)
static bool validUrl(const QString &url)
{
	static const QRegularExpression re(
		"\\Ahttps://script\\.google\\.com/(a/)?macros/([A-Za-z0-9.-]+/)?s/[A-Za-z0-9_-]+/exec\\z");
	return re.match(url).hasMatch();
}

static QCefWidget *chatWidget()
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!main)
		return nullptr;
	auto *dock = main->findChild<QDockWidget *>("OneSevenLiveChatDock");
	QWidget *w = dock ? dock->widget() : nullptr;
	return (w && w->inherits("QCefWidget")) ? static_cast<QCefWidget *>(w) : nullptr;
}

static void replace(std::string &s, const std::string &from, const std::string &to)
{
	const auto pos = s.find(from);
	if (pos != std::string::npos)
		s.replace(pos, from.size(), to);
}

// 何度実行しても安全。ページ再読み込みやドック再作成に追従するため定期的に呼ぶ
static void inject()
{
	QCefWidget *w = chatWidget();
	if (!w)
		return;
	std::string js = WATCHER_JS;
	replace(js, "__PORT__", std::to_string(port));
	replace(js, "__READ_NAME__", readName ? "true" : "false");
	replace(js, "__ENABLED__", enabled ? "true" : "false");
	const auto flag = [](bool v) { return std::string(v ? "true" : "false"); };
	replace(js, "__KINDS__",
		"{gift:" + flag(gift) + ",poke:" + flag(poke) + ",like:" + flag(like) + ",yell:" + flag(yell) + ",join:" + flag(join) +
		",share:" + flag(share) + "}");
	replace(js, "__TR__",
		"{url:'" + trUrl.toStdString() + "',en:" + flag(trEn) + ",zh:" + flag(trZh) + ",ko:" + flag(trKo) + "}");
	replace(js, "__VOLUME__", std::to_string(useVolume ? volume : -1));
	w->executeJavaScript(js);
}

static void editVolume()
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	QDialog dialog(main);
	dialog.setWindowTitle("17LIVE 棒読み: 音量の設定");

	auto *use = new QCheckBox("このプラグインで音量を指定する(オフなら棒読みちゃん側の音量)");
	use->setChecked(useVolume);
	auto *slider = new QSlider(Qt::Horizontal);
	slider->setRange(0, 100);
	slider->setMinimumWidth(260);
	slider->setValue(volume);
	auto *spin = new QSpinBox;
	spin->setRange(0, 100);
	spin->setValue(volume);
	QObject::connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
	QObject::connect(spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
	const auto enable = [slider, spin](bool on) {
		slider->setEnabled(on);
		spin->setEnabled(on);
	};
	enable(useVolume);
	QObject::connect(use, &QCheckBox::toggled, &dialog, enable);

	auto *row = new QHBoxLayout;
	row->addWidget(new QLabel("音量"));
	row->addWidget(slider, 1);
	row->addWidget(spin);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	auto *listen = buttons->addButton("試し聞き", QDialogButtonBox::ActionRole);
	listen->setAutoDefault(false);
	QObject::connect(listen, &QPushButton::clicked, &dialog, [use, spin, &dialog] {
		inject();
		QCefWidget *w = chatWidget();
		if (!w) {
			QMessageBox::information(&dialog, "17LIVE 棒読み", "先に17LIVEのコメント画面を開いてください。");
			return;
		}
		const int v = use->isChecked() ? spin->value() : -1;
		w->executeJavaScript("window.__bouyomiSpeak && window.__bouyomiSpeak('この音量で読み上げます', " +
				     std::to_string(v) + ");");
	});
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

	auto *layout = new QVBoxLayout(&dialog);
	layout->addWidget(use);
	layout->addLayout(row);
	layout->addWidget(buttons);

	if (dialog.exec() != QDialog::Accepted)
		return;
	useVolume = use->isChecked();
	volume = spin->value();
	auto s = settings();
	s.setValue("useVolume", useVolume);
	s.setValue("volume", volume);
	inject();
}

static void editTranslateUrl()
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	bool ok = false;
	const QString url = QInputDialog::getText(main, "17LIVE 棒読み: 翻訳の設定",
						  "Google Apps Script のウェブアプリURL(空欄にすると翻訳しません)",
						  QLineEdit::Normal, trUrl, &ok)
				    .trimmed();
	if (!ok)
		return;
	if (!url.isEmpty() && !validUrl(url)) {
		QMessageBox::warning(main, "17LIVE 棒読み: 翻訳の設定",
				     "URLが正しくありません。\nhttps://script.google.com/ で始まり /exec で終わるURLを貼り付けてください。");
		return;
	}
	trUrl = url;
	settings().setValue("translateUrl", url);
	inject();
}

static void addToggle(const char *label, const char *key, bool *value)
{
	auto *a = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(label));
	a->setCheckable(true);
	a->setChecked(*value);
	QObject::connect(a, &QAction::toggled, [key, value](bool on) {
		*value = on;
		settings().setValue(key, on);
		inject();
	});
}

static void onEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING && !timer) {
		auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		timer = new QTimer(main);
		QObject::connect(timer.data(), &QTimer::timeout, inject);
		timer->start(2000);
	} else if (event == OBS_FRONTEND_EVENT_EXIT) {
		delete timer.data();
	}
}

bool obs_module_load(void)
{
	auto s = settings();
	enabled = s.value("enabled", true).toBool();
	readName = s.value("readName", true).toBool();
	port = s.value("port", 50080).toInt();
	gift = s.value("gift", true).toBool();
	poke = s.value("poke", true).toBool();
	like = s.value("like", true).toBool();
	yell = s.value("yell", true).toBool();
	join = s.value("join", true).toBool();
	share = s.value("share", true).toBool();
	useVolume = s.value("useVolume", false).toBool();
	volume = qBound(0, s.value("volume", 50).toInt(), 100);
	trEn = s.value("translateEn", true).toBool();
	trZh = s.value("translateZh", true).toBool();
	trKo = s.value("translateKo", true).toBool();
	trUrl = s.value("translateUrl").toString();
	if (!validUrl(trUrl))
		trUrl.clear();

	addToggle("17LIVE 棒読み: 読み上げる", "enabled", &enabled);
	addToggle("17LIVE 棒読み: 名前も読む", "readName", &readName);

	auto *volumeAction =
		static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("17LIVE 棒読み: 音量の設定..."));
	QObject::connect(volumeAction, &QAction::triggered, editVolume);

	addToggle("17LIVE 棒読み: ギフトを読む", "gift", &gift);
	addToggle("17LIVE 棒読み: Pokeを読む", "poke", &poke);
	addToggle("17LIVE 棒読み: いいねを読む", "like", &like);
	addToggle("17LIVE 棒読み: エールを読む", "yell", &yell);

	addToggle("17LIVE 棒読み: 参加通知を読む", "join", &join);
	addToggle("17LIVE 棒読み: シェアを読む", "share", &share);

	addToggle("17LIVE 棒読み: 英語を日本語に翻訳", "translateEn", &trEn);
	addToggle("17LIVE 棒読み: 中国語を日本語に翻訳", "translateZh", &trZh);
	addToggle("17LIVE 棒読み: 韓国語を日本語に翻訳", "translateKo", &trKo);

	auto *urlAction =
		static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("17LIVE 棒読み: 翻訳の設定(URL)..."));
	QObject::connect(urlAction, &QAction::triggered, editTranslateUrl);

	auto *trTest = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("17LIVE 棒読み: 翻訳テスト"));
	QObject::connect(trTest, &QAction::triggered, [] {
		inject();
		if (QCefWidget *w = chatWidget())
			w->executeJavaScript("window.__bouyomiTestTranslate && window.__bouyomiTestTranslate();");
		else
			obs_log(LOG_WARNING, "17LIVE chat dock not found");
	});

	auto *test = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("17LIVE 棒読み: テスト読み上げ"));
	QObject::connect(test, &QAction::triggered, [] {
		inject();
		if (QCefWidget *w = chatWidget())
			w->executeJavaScript("window.__bouyomiSpeak && window.__bouyomiSpeak('読み上げテストです');");
		else
			obs_log(LOG_WARNING, "17LIVE chat dock not found");
	});

	obs_frontend_add_event_callback(onEvent, nullptr);
	obs_log(LOG_INFO, "loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
}
