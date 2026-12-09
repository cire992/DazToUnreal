#include "DzSceneWalker.h"

#include <dzscene.h>
#include <dznode.h>
#include <dzbone.h>
#include <dzfigure.h>
#include <dzskeleton.h>
#include <dzlight.h>
#include <dzcamera.h>
#include <dzinstancenode.h>
#include <dzfloatproperty.h>
#include <dzmodifier.h>
#include <dzmorph.h>
#include <cmath>
#include <dzobject.h>
#include <dzpresentation.h>

#include "DzBridgeAction.h"

void DzSceneWalker::walk()
{
	m_visibleNodes.clear();
	m_followTargets.clear();
	m_entries.clear();
	m_warnings.clear();
	m_skippedLights = 0;
	m_skippedCameras = 0;
	m_skippedHidden = 0;

	// Pass 1: gather every visible node, depth first from the scene roots, so the
	// export order follows the Scene pane.
	const int numNodes = dzScene->getNumNodes();
	for (int i = 0; i < numNodes; i++)
	{
		DzNode* node = dzScene->getNode(i);
		if (node && node->getNodeParent() == nullptr)
		{
			collect(node);
		}
	}

	// Figures that something follows take the figure path, whatever their type
	foreach (DzNode* node, m_visibleNodes)
	{
		DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(node);
		if (skeleton && skeleton->getFollowTarget())
		{
			m_followTargets.insert(findRootFigure(skeleton));
		}
	}

	// Pass 2: classify
	foreach (DzNode* node, m_visibleNodes)
	{
		classify(node);
	}
}

void DzSceneWalker::collect(DzNode* node)
{
	if (qobject_cast<DzLight*>(node))
	{
		m_skippedLights++;
		return;
	}
	if (qobject_cast<DzCamera*>(node))
	{
		m_skippedCameras++;
		return;
	}
	if (!node->isVisible())
	{
		// Hidden nodes are skipped together with their children
		if (!qobject_cast<DzBone*>(node))
		{
			m_skippedHidden++;
		}
		return;
	}

	// Bones are never exported themselves, but props can be parented to them
	if (!qobject_cast<DzBone*>(node))
	{
		m_visibleNodes.append(node);
	}

	const int numChildren = node->getNumNodeChildren();
	for (int i = 0; i < numChildren; i++)
	{
		DzNode* child = node->getNodeChild(i);
		if (child)
		{
			collect(child);
		}
	}
}

void DzSceneWalker::classify(DzNode* node)
{
	DzSceneWalkEntry entry;
	entry.node = node;

	DzInstanceNode* instanceNode = qobject_cast<DzInstanceNode*>(node);
	if (instanceNode)
	{
		entry.kind = DzSceneWalkEntry::Instance;
		entry.instanceTarget = instanceNode->getTarget();
		if (entry.instanceTarget == nullptr)
		{
			m_warnings.append(QString("Node instance \"%1\" has no target and was skipped.").arg(node->getLabel()));
			return;
		}
		m_entries.append(entry);
		return;
	}

	DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(node);
	if (skeleton && skeleton->getFollowTarget())
	{
		DzSkeleton* root = findRootFigure(skeleton);
		if (!m_visibleNodes.contains(root))
		{
			m_warnings.append(QString("\"%1\" follows a figure that is hidden or not exported, so it was skipped.").arg(node->getLabel()));
			return;
		}
		entry.kind = DzSceneWalkEntry::FigureItem;
		entry.figureRoot = root;
		entry.itemType = itemTypeOf(node);
		m_entries.append(entry);
		return;
	}

	if (node->getObject() == nullptr)
	{
		// Groups and null nodes carry no mesh; their children were collected already
		return;
	}

	if (isFigurePath(node))
	{
		entry.kind = DzSceneWalkEntry::FigureBody;
		entry.figureRoot = node;
		entry.itemType = "Body";
		m_entries.append(entry);
		return;
	}

	entry.kind = DzSceneWalkEntry::Prop;
	m_entries.append(entry);
}

bool DzSceneWalker::isFigurePath(DzNode* node) const
{
	if (node == nullptr || qobject_cast<DzInstanceNode*>(node))
	{
		return false;
	}
	DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(node);
	if (skeleton && (skeleton->getFollowTarget() || isActor(node) || m_followTargets.contains(skeleton)))
	{
		return true;
	}
	// A prop with a morph dialed in or a posed bone is baked like a figure (spec decision 2)
	return node->getObject() != nullptr && isModified(node);
}

QList<DzNode*> DzSceneWalker::figureItems(DzNode* root)
{
	QList<DzNode*> items;
	DzSkeleton* rootSkeleton = qobject_cast<DzSkeleton*>(root);
	if (rootSkeleton)
	{
		collectFollowers(root, rootSkeleton, items);
	}
	return items;
}

void DzSceneWalker::collectFollowers(DzNode* node, DzSkeleton* root, QList<DzNode*>& items)
{
	const int numChildren = node->getNumNodeChildren();
	for (int i = 0; i < numChildren; i++)
	{
		DzNode* child = node->getNodeChild(i);
		if (child == nullptr || !child->isVisible())
		{
			continue;
		}
		DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(child);
		if (skeleton && skeleton->getFollowTarget() && findRootFigure(skeleton) == root)
		{
			items.append(child);
		}
		// Followers sit under the figure, its bones or another follower
		collectFollowers(child, root, items);
	}
}

QString DzSceneWalker::itemTypeOf(DzNode* follower)
{
	if (DZ_BRIDGE_NAMESPACE::DzBridgeAction::isGeograft(follower))
	{
		return "Geograft";
	}
	if (follower->getPresentation() && follower->getPresentation()->getType().startsWith("Follower/Hair", Qt::CaseInsensitive))
	{
		return "Hair";
	}
	return "Wardrobe";
}

bool DzSceneWalker::isModified(DzNode* node, QString* reason)
{
	const double tolerance = 1e-4;

	DzObject* object = node->getObject();
	if (object)
	{
		for (int i = 0; i < object->getNumModifiers(); i++)
		{
			DzMorph* morph = qobject_cast<DzMorph*>(object->getModifier(i));
			DzFloatProperty* value = morph ? morph->getValueChannel() : nullptr;
			if (value && std::fabs(value->getValue() - value->getDefaultValue()) > tolerance)
			{
				if (reason) *reason = QString("morph \"%1\" is at %2").arg(value->getLabel()).arg(value->getValue());
				return true;
			}
		}
	}

	DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(node);
	if (skeleton)
	{
		DzBoneList bones;
		skeleton->getAllBones(bones);
		foreach (DzBone* bone, bones)
		{
			DzFloatProperty* controls[] = {
				bone->getXRotControl(), bone->getYRotControl(), bone->getZRotControl(),
				bone->getXPosControl(), bone->getYPosControl(), bone->getZPosControl(),
				bone->getScaleControl(), bone->getXScaleControl(), bone->getYScaleControl(), bone->getZScaleControl() };
			for (int c = 0; c < 10; c++)
			{
				if (controls[c] && std::fabs(controls[c]->getValue() - controls[c]->getDefaultValue()) > tolerance)
				{
					if (reason) *reason = QString("bone \"%1\" is posed (%2)").arg(bone->getLabel()).arg(controls[c]->getLabel());
					return true;
				}
			}
		}
	}
	return false;
}

DzSkeleton* DzSceneWalker::findRootFigure(DzSkeleton* skeleton)
{
	DzSkeleton* current = skeleton;
	// Guard against a follow loop; real scenes are only a few levels deep
	for (int depth = 0; depth < 32 && current && current->getFollowTarget(); depth++)
	{
		current = current->getFollowTarget();
	}
	return current;
}

bool DzSceneWalker::isActor(DzNode* node)
{
	DzPresentation* presentation = node->getPresentation();
	return presentation && presentation->getType().startsWith("Actor", Qt::CaseInsensitive);
}

int DzSceneWalker::countKind(DzSceneWalkEntry::Kind kind) const
{
	int count = 0;
	foreach (const DzSceneWalkEntry& entry, m_entries)
	{
		if (entry.kind == kind)
		{
			count++;
		}
	}
	return count;
}

QString DzSceneWalker::kindName(DzSceneWalkEntry::Kind kind)
{
	switch (kind)
	{
	case DzSceneWalkEntry::FigureBody: return "Figure";
	case DzSceneWalkEntry::FigureItem: return "FigureItem";
	case DzSceneWalkEntry::Prop: return "Prop";
	case DzSceneWalkEntry::Instance: return "Instance";
	}
	return "Unknown";
}
