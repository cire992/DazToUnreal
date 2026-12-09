#include "DzSceneShotDialog.h"

#include <QtCore/qdir.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qsettings.h>
#include <qformlayout.h>
#include <qlabel.h>
#include <qlineedit.h>

#include <dzapp.h>
#include <dzscene.h>

#include "DzSceneNaming.h"
#include "DzSceneSettings.h"

DzSceneShotDialog::DzSceneShotDialog(QWidget* parent, const QString& exportRoot) :
	DzBasicDialog(parent, "DazToUnrealSceneShot"),
	m_exportRoot(exportRoot)
{
	setWindowTitle(tr("Daz to Unreal: Export Scene"));

	// Default scene name: the saved scene file, otherwise the last scene exported
	QString sceneName = DzSceneNaming::sanitizeName(QFileInfo(dzScene->getFilename()).completeBaseName());
	if (sceneName.isEmpty())
	{
		QSettings settings("Daz 3D", "DazToUnreal");
		sceneName = settings.value(DzSceneSettings::KEY_LAST_SCENE).toString();
	}
	if (sceneName.isEmpty())
	{
		sceneName = "Scene";
	}

	m_sceneNameEdit = new QLineEdit(sceneName, this);
	m_sceneNameEdit->setWhatsThis(tr("Name of the scene in Unreal. Shots are stored under DazScenes/<Scene>/."));
	m_lastSuggestion = suggestShotFor(sceneName);
	m_shotNameEdit = new QLineEdit(m_lastSuggestion, this);
	m_shotNameEdit->setWhatsThis(tr("Name of this shot. The level instance is named <Scene>_<Shot>. Exporting an existing shot again replaces it."));

	m_folderLabel = new QLabel(this);
	m_folderLabel->setWordWrap(true);
	m_statusLabel = new QLabel(this);
	m_statusLabel->setWordWrap(true);

	QFormLayout* layout = new QFormLayout();
	layout->addRow(tr("Scene Name"), m_sceneNameEdit);
	layout->addRow(tr("Shot Name"), m_shotNameEdit);
	layout->addRow(tr("Export Folder"), m_folderLabel);
	layout->addRow(tr("Unreal Port"), new QLabel(QString::number(DzSceneSettings::port()), this));
	layout->addRow("", m_statusLabel);
	addLayout(layout);

	setAcceptButtonText(tr("Export"));
	setMinimumWidth(480);

	connect(m_sceneNameEdit, SIGNAL(textChanged(const QString&)), this, SLOT(handleSceneNameChanged(const QString&)));
	connect(m_shotNameEdit, SIGNAL(textChanged(const QString&)), this, SLOT(handleShotNameChanged(const QString&)));

	updateStatus();
	m_shotNameEdit->setFocus();
	m_shotNameEdit->selectAll();
}

QString DzSceneShotDialog::getSceneName() const
{
	return DzSceneNaming::sanitizeName(m_sceneNameEdit->text());
}

QString DzSceneShotDialog::getShotName() const
{
	return DzSceneNaming::sanitizeName(m_shotNameEdit->text());
}

void DzSceneShotDialog::rememberNames() const
{
	QSettings settings("Daz 3D", "DazToUnreal");
	settings.setValue(DzSceneSettings::KEY_LAST_SCENE, getSceneName());
	settings.setValue(QString(DzSceneSettings::KEY_LAST_SHOT_PREFIX) + getSceneName(), getShotName());
}

QString DzSceneShotDialog::suggestShotFor(const QString& sceneName) const
{
	const QString cleanScene = DzSceneNaming::sanitizeName(sceneName);
	QSettings settings("Daz 3D", "DazToUnreal");
	const QString lastShot = cleanScene.isEmpty() ? QString() : settings.value(QString(DzSceneSettings::KEY_LAST_SHOT_PREFIX) + cleanScene).toString();
	const QStringList shots = cleanScene.isEmpty() ? QStringList() : DzSceneNaming::existingShots(m_exportRoot + "/" + cleanScene);
	return DzSceneNaming::suggestNextShotName(shots, lastShot);
}

void DzSceneShotDialog::handleSceneNameChanged(const QString& text)
{
	// Follow the new scene's sequence unless the user typed their own shot name
	if (m_shotNameEdit->text() == m_lastSuggestion)
	{
		m_lastSuggestion = suggestShotFor(text);
		m_shotNameEdit->blockSignals(true);
		m_shotNameEdit->setText(m_lastSuggestion);
		m_shotNameEdit->blockSignals(false);
	}
	updateStatus();
}

void DzSceneShotDialog::handleShotNameChanged(const QString& text)
{
	Q_UNUSED(text);
	updateStatus();
}

void DzSceneShotDialog::updateStatus()
{
	const QString scene = getSceneName();
	const QString shot = getShotName();
	const bool bValid = !scene.isEmpty() && !shot.isEmpty();
	setAcceptButtonEnabled(bValid);

	if (!bValid)
	{
		m_folderLabel->setText("");
		m_statusLabel->setText(tr("Enter a scene name and a shot name."));
		return;
	}

	const QString shotFolder = m_exportRoot + "/" + scene + "/" + shot;
	m_folderLabel->setText(QDir::toNativeSeparators(shotFolder));

	QStringList notes;
	if (scene != m_sceneNameEdit->text().trimmed() || shot != m_shotNameEdit->text().trimmed())
	{
		notes.append(tr("Names are saved as %1_%2 (only letters, digits, _ and - are kept).").arg(scene).arg(shot));
	}
	if (QDir(shotFolder).exists())
	{
		notes.append(tr("<b>%1 already exists and will be replaced.</b>").arg(shot));
	}
	m_statusLabel->setText(notes.join("<br>"));
}

#include "moc_DzSceneShotDialog.cpp"
