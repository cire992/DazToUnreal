#include "DzUnrealSceneAction.h"

#include <QMessageBox>
#include <QtCore/qdir.h>
#include <QtCore/qfileinfo.h>
#include <QtNetwork/qudpsocket.h>
#include <QtNetwork/qhostaddress.h>

#include <QtCore/qdatetime.h>

#include <dzapp.h>
#include <dzcolorproperty.h>
#include <dzcontentmgr.h>
#include <dzimageproperty.h>
#include <dzjsonwriter.h>
#include <dzmainwindow.h>
#include <dzmaterial.h>
#include <dznode.h>
#include <dznumericproperty.h>
#include <dzobject.h>
#include <dzprogress.h>
#include <dzscene.h>
#include <dzshape.h>
#include <dztexture.h>
#include <dpcimages.h>

#include "DzSceneExporter.h"
#include "DzSceneLog.h"
#include "DzSceneManifestWriter.h"
#include "DzSceneSettings.h"
#include "DzSceneShotDialog.h"
#include "DzSceneWalker.h"

// The Unreal plugin reads one datagram into a 2048-byte buffer
static const int MAX_DATAGRAM_BYTES = 2048;

DzUnrealSceneAction::DzUnrealSceneAction() :
	DzBridgeAction(tr("Daz to Unreal: &Export Scene"), tr("Export the whole scene to Unreal as static meshes."))
{
	m_nNonInteractiveMode = 0;
	m_sAssetType = QString("SceneShot");

	// Scene export never creates normal maps from height maps (it writes temporary files)
	m_bGenerateNormalMaps = false;

#ifndef VODS_LOCAL_BUILD
	QString iconName = "icon";
	QPixmap basePixmap = QPixmap::fromImage(getEmbeddedImage(iconName.toLatin1()));
	QIcon icon;
	icon.addPixmap(basePixmap, QIcon::Normal, QIcon::Off);
	QAction::setIcon(icon);
#endif
}

QString DzUnrealSceneAction::readGuiRootFolder()
{
	return DzSceneSettings::intermediatePath();
}

void DzUnrealSceneAction::executeAction()
{
	DzMainWindow* mw = dzApp->getInterface();
	if (!mw)
	{
		QMessageBox::warning(0, tr("Error"), tr("The main window has not been created yet."), QMessageBox::Ok);
		return;
	}

	if (!DzSceneSettings::isEnabled())
	{
		QMessageBox::information(mw, tr("Daz to Unreal: Export Scene"),
			tr("Scene export is turned off.\n\nTurn it on in the Daz to Unreal dialog under Advanced Settings > Enable Scene Export."),
			QMessageBox::Ok);
		return;
	}

	const QString exportRoot = DzSceneSettings::exportRoot();

	// The Unreal plugin's listener reads the file path it receives as ANSI, so a
	// path with other characters can't arrive (the same holds for the asset export)
	for (int i = 0; i < exportRoot.length(); i++)
	{
		if (exportRoot[i].unicode() > 127)
		{
			QMessageBox::warning(mw, tr("Daz to Unreal: Export Scene"),
				tr("The Intermediate Folder contains characters Unreal can't receive:\n\n%1\n\n"
					"Choose a folder whose path uses only plain (ASCII) characters in the Daz to Unreal dialog under Advanced Settings.")
					.arg(QDir::toNativeSeparators(exportRoot)), QMessageBox::Ok);
			return;
		}
	}

	DzSceneShotDialog dialog(mw, exportRoot);
	if (dialog.exec() != QDialog::Accepted)
	{
		return;
	}

	DzSceneManifestInfo info;
	info.sceneName = dialog.getSceneName();
	info.shotName = dialog.getShotName();
	info.exportFolder = exportRoot + "/" + info.sceneName + "/" + info.shotName;
	info.propFolder = exportRoot + "/_Props";
	info.dazSceneFile = QDir::fromNativeSeparators(dzScene->getFilename());

	QString errorMessage;
	if (!prepareShotFolder(info.exportFolder, errorMessage) || !QDir().mkpath(info.propFolder))
	{
		if (errorMessage.isEmpty())
		{
			errorMessage = tr("Unable to create %1").arg(info.propFolder);
		}
		QMessageBox::warning(mw, tr("Daz to Unreal: Export Scene"), errorMessage, QMessageBox::Ok);
		return;
	}

	DzSceneLog::open(info.exportFolder + "/SceneExport.log");
	DzSceneLog::write(QString("Exporting %1_%2 from %3").arg(info.sceneName).arg(info.shotName).arg(info.dazSceneFile));

	DzSceneWalker walker;
	walker.walk();
	DzSceneLog::write(QString("Scene walked: %1 entries").arg(walker.getEntries().size()));

	DzProgress progress(tr("Exporting scene to Unreal..."), walker.getEntries().size() + 1, false, true);

	DzSceneExportData exportData;
	DzSceneExporter exporter(info.propFolder, info.exportFolder, info.sceneName, info.shotName);
	exporter.exportScene(walker, exportData, &progress);

	// Textures in Daz's temp folder (layered images and the like) are copied by the
	// bridge's exportAssetWithDtu into <Scene>/<Shot>/ExportTextures
	m_sRootFolder = exportRoot + "/" + info.sceneName;
	m_sExportSubfolder = info.shotName;
	m_sTempTextureFolder = info.exportFolder + "/ExportTextures/";
	m_pExportData = &exportData;
	DzSceneLog::write("Writing the manifest");
	const QString manifestPath = DzSceneManifestWriter::write(info, walker, exportData, *this, errorMessage);
	m_pExportData = nullptr;
	progress.step();
	progress.finish();
	DzSceneLog::write(manifestPath.isEmpty() ? QString("Manifest failed: ") + errorMessage : QString("Manifest written: ") + manifestPath);
	DzSceneLog::close();
	if (manifestPath.isEmpty())
	{
		QMessageBox::warning(mw, tr("Daz to Unreal: Export Scene"), errorMessage, QMessageBox::Ok);
		return;
	}

	dialog.rememberNames();

	if (!sendToUnreal(manifestPath, errorMessage))
	{
		QMessageBox::warning(mw, tr("Daz to Unreal: Export Scene"), errorMessage, QMessageBox::Ok);
		return;
	}

	// Counts are placements: what will appear in the shot
	const int bodies = exportData.countPlacements("Figure");
	const int items = exportData.countPlacements("FigureItem");
	QString summary = tr("Exported %1_%2:\n\n%3 figure(s) with %4 item(s)\n%5 prop(s)\n%6 instance placement(s)\n\nSkipped: %7 light(s), %8 camera(s), %9 hidden node(s)")
		.arg(info.sceneName).arg(info.shotName)
		.arg(bodies).arg(bodies + items)
		.arg(exportData.countPlacements("Prop"))
		.arg(exportData.countPlacements("Instance"))
		.arg(walker.getSkippedLights()).arg(walker.getSkippedCameras()).arg(walker.getSkippedHidden());
	summary += tr("\n\n%1 mesh file(s), %2 material set(s), %3 texture(s)")
		.arg(exportData.meshes.size()).arg(exportData.materialSets.size()).arg(exportData.textures.size());
	const QStringList warnings = walker.getWarnings() + exportData.warnings;
	if (!warnings.isEmpty())
	{
		summary += tr("\n\nWarnings:\n") + warnings.join("\n");
	}
	summary += tr("\n\nPlease switch to Unreal to continue with the import.");
	QMessageBox::information(mw, tr("Daz to Unreal: Export Scene"), summary, QMessageBox::Ok);
}

void DzUnrealSceneAction::writeSurfaces(DzJsonWriter& writer, DzNode* node)
{
	DzObject* object = node ? node->getObject() : nullptr;
	DzShape* shape = object ? object->getCurrentShape() : nullptr;
	if (shape == nullptr)
	{
		return;
	}
	// The same calls the bridge's writeAllMaterials makes for one node
	for (int i = 0; i < shape->getNumMaterials(); i++)
	{
		DzMaterial* material = shape->getMaterial(i);
		if (material == nullptr)
		{
			continue;
		}
		DzPropertyListIterator properties = material->propertyListIterator();
		startMaterialBlock(node, writer, nullptr, material);
		while (properties.hasNext())
		{
			writeMaterialProperty(node, writer, nullptr, material, properties.next());
		}
		finishMaterialBlock(writer);
	}
}

void DzUnrealSceneAction::writeMaterialProperty(DzNode* Node, DzJsonWriter& Writer, QTextStream* pCSVstream, DzMaterial* Material, DzProperty* Property)
{
	DzBridgeAction::writeMaterialProperty(Node, Writer, pCSVstream, Material, Property);

	if (m_pExportData == nullptr || Property == nullptr)
	{
		return;
	}
	// Same texture sources the bridge reads
	QString textureFile;
	if (DzImageProperty* image = qobject_cast<DzImageProperty*>(Property))
	{
		textureFile = image->getValue() ? image->getValue()->getFilename() : QString();
	}
	else if (DzNumericProperty* numeric = qobject_cast<DzNumericProperty*>(Property))
	{
		// DzColorProperty is a DzNumericProperty too
		textureFile = numeric->getMapValue() ? numeric->getMapValue()->getFilename() : QString();
	}
	if (!textureFile.isEmpty())
	{
		recordTexture(textureFile);
	}
}

void DzUnrealSceneAction::recordTexture(const QString& textureFile)
{
	DzSceneTexture texture;
	texture.source = textureFile;
	if (isTemporaryFile(textureFile))
	{
		// The bridge wrote this copy's path into the property
		texture.bTemporary = true;
		texture.source = m_sTempTextureFolder + QFileInfo(textureFile).fileName();
		if (!QFileInfo(texture.source).exists() && QFileInfo(texture.source + "_%i").exists())
		{
			texture.source += "_%i";
		}
	}
	if (m_pExportData->textures.contains(texture.source))
	{
		return;
	}

	const QFileInfo fileInfo(texture.source);
	texture.bExists = fileInfo.exists();
	texture.size = texture.bExists ? fileInfo.size() : 0;
	texture.modified = texture.bExists ? fileInfo.lastModified().toUTC().toString(Qt::ISODate) : QString();
	if (texture.bTemporary)
	{
		// Named by content, so the same generated image always lands on the same asset
		const QString suffix = QFileInfo(textureFile).suffix();
		texture.runtimePath = "Generated/" + getMD5(texture.source) + (suffix.isEmpty() ? QString() : "." + suffix);
	}
	else
	{
		texture.runtimePath = runtimePathFor(texture.source);
	}
	if (!texture.bExists)
	{
		m_pExportData->warnings.append(QString("Texture not found: %1").arg(texture.source));
	}
	m_pExportData->textures.insert(texture.source, texture);
}

QString DzUnrealSceneAction::runtimePathFor(const QString& file)
{
	// Path inside the content library, for example Runtime/Textures/Vendor/Product/x.jpg
	const QString normalized = QDir::fromNativeSeparators(file);
	QString relative = QDir::fromNativeSeparators(dzApp->getContentMgr()->getRelativePath(normalized, true));
	while (relative.startsWith("/"))
	{
		relative.remove(0, 1);
	}
	if (!relative.isEmpty() && !QDir::isAbsolutePath(relative) && relative.compare(normalized, Qt::CaseInsensitive) != 0)
	{
		return relative;
	}

	// Outside every content folder: Custom/<last two folders>/<file>
	QStringList parts = normalized.split('/');
	parts.removeAll(QString());
	QStringList tail;
	for (int i = qMax(0, parts.size() - 3); i < parts.size(); i++)
	{
		// Drop a drive letter if the file sits close to the root
		if (!(i == 0 && parts[i].endsWith(':')))
		{
			tail.append(parts[i]);
		}
	}
	return "Custom/" + tail.join("/");
}

bool DzUnrealSceneAction::prepareShotFolder(const QString& shotFolder, QString& errorMessage)
{
	// Re-exporting a shot replaces it, so nothing from the last export lingers
	QDir dir(shotFolder);
	if (dir.exists() && !removeFolderContents(shotFolder))
	{
		errorMessage = tr("Unable to clear %1. Close any program using files in it and try again.").arg(QDir::toNativeSeparators(shotFolder));
		return false;
	}
	if (!QDir().mkpath(shotFolder))
	{
		errorMessage = tr("Unable to create %1").arg(QDir::toNativeSeparators(shotFolder));
		return false;
	}
	return true;
}

bool DzUnrealSceneAction::removeFolderContents(const QString& folder)
{
	// Qt 4 has no QDir::removeRecursively
	bool bSuccess = true;
	QDir dir(folder);
	QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
	foreach (const QFileInfo& entry, entries)
	{
		if (entry.isDir() && !entry.isSymLink())
		{
			bSuccess = removeFolderContents(entry.absoluteFilePath()) && bSuccess;
			bSuccess = dir.rmdir(entry.fileName()) && bSuccess;
		}
		else
		{
			bSuccess = QFile::remove(entry.absoluteFilePath()) && bSuccess;
		}
	}
	return bSuccess;
}

bool DzUnrealSceneAction::sendToUnreal(const QString& manifestPath, QString& errorMessage)
{
	const QByteArray message = manifestPath.toUtf8();
	if (message.size() >= MAX_DATAGRAM_BYTES)
	{
		errorMessage = tr("The manifest path is too long to send to Unreal (%1 bytes, limit %2). Use a shorter Intermediate Folder, scene name or shot name.")
			.arg(message.size()).arg(MAX_DATAGRAM_BYTES - 1);
		return false;
	}

	// Same handoff as the bridge: one datagram with the file path
	QUdpSocket* sendSocket = new QUdpSocket(this);
	sendSocket->connectToHost(QHostAddress("127.0.0.1"), DzSceneSettings::port());
	sendSocket->write(message);
	return true;
}

#include "moc_DzUnrealSceneAction.cpp"
