#include "SourceControl/SourceControlProvider.h"
#include "SourceControl/SourceControl.h"
#include "SourceControl/SourceControlContentReply.h"
#include "SourceControl/SourceControlHistoryReply.h"
namespace YSSCore::SourceControl {
	class SourceControlProviderPrivate {
		friend class SourceControlProvider;
		friend class SourceControlManager;
	protected:
		QList<SourceControl*> SourceControls;
	};

	SourceControlProvider::SourceControlProvider(const QString& name, const QString& id, Visindigo::General::Plugin* plugin) :
		Visindigo::General::PluginModule(plugin, id, YSSPluginModule_SourceControlProvider, name), d(new SourceControlProviderPrivate()) {
	}

	SourceControlProvider::~SourceControlProvider() {
		clearSourceControls();
		delete d;
		d = nullptr;
	}

	QIcon SourceControlProvider::getProviderIcon() const {
		return QIcon();
	}

	bool SourceControlProvider::executeAction(SourceControl* sourceControl, const QString& actionID, const QList<SourceControlResourceState>& resources) {
		Q_UNUSED(sourceControl);
		Q_UNUSED(actionID);
		Q_UNUSED(resources);
		return false;
	}

	SourceControlContentReply* SourceControlProvider::requestOriginalContent(SourceControl* sourceControl, const YSSCore::General::YSSURI& uri, const QString& revisionID) {
		Q_UNUSED(sourceControl);
		Q_UNUSED(uri);
		Q_UNUSED(revisionID);
		return nullptr;
	}

	SourceControlHistoryReply* SourceControlProvider::requestHistory(SourceControl* sourceControl, const YSSCore::General::YSSURI& uri, const QString& fromRevisionID, quint32 maxCount) {
		Q_UNUSED(sourceControl);
		Q_UNUSED(uri);
		Q_UNUSED(fromRevisionID);
		Q_UNUSED(maxCount);
		return nullptr;
	}

	QString SourceControlProvider::getWorkspaceNotice() const {
		return QString();
	}

	QList<SourceControlAction> SourceControlProvider::getWorkspaceActions() const {
		return QList<SourceControlAction>();
	}

	bool SourceControlProvider::executeWorkspaceAction(const QString& actionID) {
		Q_UNUSED(actionID);
		return false;
	}

	void SourceControlProvider::onModuleDisable() {
		clearSourceControls();
	}

	SourceControl* SourceControlProvider::createSourceControl(const QString& sourceControlID, const YSSCore::General::YSSURI& sourceControlRootUri) {
		if (sourceControlID.isEmpty()) {
			return nullptr;
		}
		for (SourceControl* existing : d->SourceControls) {
			if (existing->getSourceControlID() == sourceControlID) {
				return nullptr;
			}
		}
		SourceControl* control = new SourceControl(this, sourceControlID, sourceControlRootUri, this);
		d->SourceControls.append(control);
		emit sourceControlAdded(control);
		return control;
	}

	void SourceControlProvider::removeSourceControl(SourceControl* sourceControl) {
		if (sourceControl == nullptr || !d->SourceControls.contains(sourceControl)) {
			return;
		}
		d->SourceControls.removeAll(sourceControl);
		emit sourceControlRemoved(sourceControl);
		sourceControl->deleteLater();
	}

	void SourceControlProvider::clearSourceControls() {
		while (!d->SourceControls.isEmpty()) {
			removeSourceControl(d->SourceControls.first());
		}
	}

	QList<SourceControl*> SourceControlProvider::getOwnedSourceControls() const {
		return d->SourceControls;
	}
}
