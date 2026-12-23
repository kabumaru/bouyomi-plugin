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
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <string>

#include "app-volume.hpp"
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
static bool useVolume = false;     // false なら音量に触らない
static bool restoreVolume = false; // オフにした後、元の音量(100)へ戻す必要がある
static QString volumeApps = "BouyomiChan, CeVIO";
static int volume = 50;

static QSettings settings()
{
	return QSettings("obs-17live-bouyomi", "settings");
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
	w->executeJavaScript(js);
}

static QStringList appList(const QString &text)
{
	QStringList apps;
	for (const QString &part : text.split(',')) {
		const QString name = part.trimmed();
		if (name.size() >= 2)
			apps << name;
	}
	return apps;
}

// アプリが音を出し始めてから見つかるため、定期的に呼ぶ
static void applyVolume()
{
	if (useVolume) {
		restoreVolume = true;
		setAppVolume(appList(volumeApps), volume);
	} else if (restoreVolume && !setAppVolume(appList(volumeApps), 100).isEmpty()) {
		restoreVolume = false;
		settings().setValue("restoreVolume", false);
	}
}

static void editVolume()
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	const bool oldUse = useVolume;
	const int oldVolume = volume;
	const QString oldApps = volumeApps;

	QDialog dialog(main);
	dialog.setWindowTitle("17LIVE 棒読み: 音量の設定");

	auto *use = new QCheckBox("読み上げの音量を変える");
	use->setChecked(useVolume);
	auto *slider = new QSlider(Qt::Horizontal);
	slider->setRange(0, 100);
	slider->setMinimumWidth(260);
	slider->setValue(volume);
	auto *spin = new QSpinBox;
	spin->setRange(0, 100);
	spin->setValue(volume);
	auto *apps = new QLineEdit(volumeApps);
	auto *status = new QLabel("「試し聞き」を押すと、音量を変えられたアプリをここに表示します。");
	status->setWordWrap(true);
	QObject::connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
	QObject::connect(spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
	const auto enable = [slider, spin, apps](bool on) {
		slider->setEnabled(on);
		spin->setEnabled(on);
		apps->setEnabled(on);
	};
	enable(useVolume);
	QObject::connect(use, &QCheckBox::toggled, &dialog, enable);

	auto *row = new QHBoxLayout;
	row->addWidget(new QLabel("音量"));
	row->addWidget(slider, 1);
	row->addWidget(spin);
	auto *appRow = new QHBoxLayout;
	appRow->addWidget(new QLabel("対象アプリ"));
	appRow->addWidget(apps, 1);

	// 画面の内容をその場で反映する
	const auto preview = [use, spin, apps] {
		useVolume = use->isChecked();
		volume = spin->value();
		volumeApps = apps->text();
	};
	QObject::connect(spin, &QSpinBox::valueChanged, &dialog, [preview] {
		preview();
		applyVolume();
	});

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	auto *listen = buttons->addButton("試し聞き", QDialogButtonBox::ActionRole);
	listen->setAutoDefault(false);
	QObject::connect(listen, &QPushButton::clicked, &dialog, [&dialog, preview, status] {
		preview();
		applyVolume();
		inject();
		QCefWidget *w = chatWidget();
		if (!w) {
			status->setText("先に17LIVEのコメント画面を開いてください。");
			return;
		}
		w->executeJavaScript(
			"window.__bouyomiSpeak && window.__bouyomiSpeak('音量のテストです。この大きさで読み上げます');");
		status->setText("確認中...");
		QTimer::singleShot(2000, &dialog, [status] {
			if (!useVolume) {
				status->setText("音量は変えていません(チェックがオフです)。");
				return;
			}
			const QStringList found = setAppVolume(appList(volumeApps), volume);
			status->setText(found.isEmpty()
						? QString("対象アプリが見つかりません。Windowsの音量ミキサーで、読み上げ中に動くアプリの名前を確認してください。")
						: QString("音量を変えたアプリ: ") + found.join(", "));
		});
	});
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

	auto *layout = new QVBoxLayout(&dialog);
	layout->addWidget(use);
	layout->addLayout(row);
	layout->addLayout(appRow);
	layout->addWidget(status);
	layout->addWidget(buttons);

	if (dialog.exec() == QDialog::Accepted) {
		preview();
	} else {
		useVolume = oldUse;
		volume = oldVolume;
		volumeApps = oldApps;
	}
	applyVolume();
	auto s = settings();
	s.setValue("useVolume", useVolume);
	s.setValue("volume", volume);
	s.setValue("volumeApps", volumeApps);
	s.setValue("restoreVolume", restoreVolume);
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
		QObject::connect(timer.data(), &QTimer::timeout, applyVolume);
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
	volumeApps = s.value("volumeApps", volumeApps).toString();
	restoreVolume = s.value("restoreVolume", false).toBool();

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
