#pragma once
// SCENE_EXPORTER: the scene name / shot name prompt shown before a scene export.

#include <dzbasicdialog.h>

class QLabel;
class QLineEdit;

class DzSceneShotDialog : public DzBasicDialog
{
	Q_OBJECT
public:
	DzSceneShotDialog(QWidget* parent, const QString& exportRoot);
	virtual ~DzSceneShotDialog() {}

	/// Sanitized names, valid once the dialog was accepted
	QString getSceneName() const;
	QString getShotName() const;

	/// Remembers the names so the next export suggests the following shot
	void rememberNames() const;

protected slots:
	void handleSceneNameChanged(const QString& text);
	void handleShotNameChanged(const QString& text);

private:
	QString suggestShotFor(const QString& sceneName) const;
	void updateStatus();

	QString m_exportRoot;
	QString m_lastSuggestion;
	QLineEdit* m_sceneNameEdit = nullptr;
	QLineEdit* m_shotNameEdit = nullptr;
	QLabel* m_folderLabel = nullptr;
	QLabel* m_statusLabel = nullptr;
};
