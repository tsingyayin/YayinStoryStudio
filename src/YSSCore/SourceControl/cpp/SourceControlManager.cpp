#include "SourceControl/SourceControlManager.h"
#include "SourceControl/SourceControl.h"
#include "SourceControl/SourceControlContentReply.h"
#include "SourceControl/SourceControlHistoryReply.h"
#include "SourceControl/SourceControlProvider.h"
#include <QtCore/qset.h>
#include <algorithm>
namespace YSSCore::SourceControl {
	namespace {
		struct DecorationMergeState {
			bool HasBadge = false;
			bool HasToolTip = false;
			bool HasColor = false;
			bool HasIcon = false;
		};

		void mergeDecoration(SourceControlDecoration& result, DecorationMergeState& state,
			const SourceControlDecoration& decoration) {
			if (!state.HasBadge && !decoration.getBadge().isEmpty()) {
				result.setBadge(decoration.getBadge());
				state.HasBadge = true;
			}
			if (!state.HasToolTip && !decoration.getToolTip().isEmpty()) {
				result.setToolTip(decoration.getToolTip());
				state.HasToolTip = true;
			}
			if (!state.HasColor && decoration.getColor().isValid()) {
				result.setColor(decoration.getColor());
				state.HasColor = true;
			}
			if (!state.HasIcon && !decoration.getIcon().isNull()) {
				result.setIcon(decoration.getIcon());
				state.HasIcon = true;
			}
			if (decoration.isFaded()) {
				result.setFaded(true);
			}
			if (decoration.isStruckThrough()) {
				result.setStruckThrough(true);
			}
		}

		int changePriority(const SourceControlResourceState& state) {
			using ChangeType = SourceControlResourceState::ChangeType;
			if (state.isConflicted()) {
				return 100;
			}
			switch (state.getChangeType()) {
			case ChangeType::Deleted:
				return 90;
			case ChangeType::Modified:
				return 80;
			case ChangeType::TypeChanged:
				return 70;
			case ChangeType::Renamed:
				return 60;
			case ChangeType::Copied:
				return 50;
			case ChangeType::Added:
				return 40;
			case ChangeType::Untracked:
				return 30;
			case ChangeType::Unknown:
			default:
				return 10;
			}
		}

		struct RankedDecoration {
			int Priority = 0;
			SourceControlDecoration Decoration;
		};
	}

	class SourceControlManagerPrivate {
		friend class SourceControlManager;
		friend class SourceControlProvider;
	protected:
		static SourceControlManager* Instance;
		SourceControlManager* q = nullptr;
		QList<SourceControlProvider*> Providers;
		QSet<SourceControl*> TrackedControls;
		YSSCore::General::YSSURI WorkspaceRoot;

		void trackControl(SourceControl* control) {
			if (control == nullptr || TrackedControls.contains(control)) {
				return;
			}
			TrackedControls.insert(control);
			auto notifyChanged = [this, control]() {
				emit q->sourceControlChanged(control);
			};
			QObject::connect(control, &SourceControl::displayNameChanged, q, notifyChanged);
			QObject::connect(control, &SourceControl::capabilitiesChanged, q, notifyChanged);
			QObject::connect(control, &SourceControl::resourceGroupsChanged, q, notifyChanged);
			QObject::connect(control, &SourceControl::actionsChanged, q, notifyChanged);
			QObject::connect(control, &SourceControl::statusItemsChanged, q, notifyChanged);
			QObject::connect(control, &SourceControl::repositoryStatusChanged, q, [this, control]() {
				emit q->sourceControlRepositoryStatusChanged(control);
			});
			QObject::connect(control, &SourceControl::repositoryStatusChanged, q, notifyChanged);
			QObject::connect(control, &SourceControl::inputBoxChanged, q, notifyChanged);
			QObject::connect(control, &QObject::destroyed, q, [this, control]() {
				TrackedControls.remove(control);
			});
		}

		void untrackControl(SourceControl* control) {
			if (control == nullptr) {
				return;
			}
			TrackedControls.remove(control);
			QObject::disconnect(control, nullptr, q, nullptr);
		}
	};

	SourceControlManager* SourceControlManagerPrivate::Instance = nullptr;

	SourceControlManager::SourceControlManager() : d(new SourceControlManagerPrivate()) {
		d->q = this;
	}

	SourceControlManager::~SourceControlManager() {
		for (SourceControlProvider* provider : d->Providers) {
			QObject::disconnect(provider, nullptr, this, nullptr);
		}
		delete d;
		d = nullptr;
		if (SourceControlManagerPrivate::Instance == this) {
			SourceControlManagerPrivate::Instance = nullptr;
		}
	}

	SourceControlManager* SourceControlManager::getInstance() {
		if (SourceControlManagerPrivate::Instance == nullptr) {
			SourceControlManagerPrivate::Instance = new SourceControlManager();
		}
		return SourceControlManagerPrivate::Instance;
	}

	void SourceControlManager::registerProvider(SourceControlProvider* provider) {
		if (provider == nullptr || d->Providers.contains(provider)) {
			return;
		}
		d->Providers.append(provider);
		connect(provider, &SourceControlProvider::sourceControlAdded, this, [this, provider](SourceControl* control) {
			if (!d->Providers.contains(provider)) {
				return;
			}
			d->trackControl(control);
			emit sourceControlAdded(control);
			});
		connect(provider, &SourceControlProvider::sourceControlRemoved, this, [this](SourceControl* control) {
			d->untrackControl(control);
			emit sourceControlRemoved(control);
			});
		connect(provider, &SourceControlProvider::workspaceNoticeChanged, this, [this, provider]() {
			if (d->Providers.contains(provider)) {
				emit providerWorkspaceNoticeChanged(provider);
			}
			});
		connect(provider, &QObject::destroyed, this, [this, provider]() {
			if (d->Providers.removeAll(provider) > 0) {
				emit providerUnregistered(provider);
			}
			});
		emit providerRegistered(provider);
		for (SourceControl* control : provider->getOwnedSourceControls()) {
			d->trackControl(control);
			emit sourceControlAdded(control);
		}
		provider->onWorkspaceRootChanged(d->WorkspaceRoot);
	}

	void SourceControlManager::unregisterProvider(SourceControlProvider* provider) {
		if (provider == nullptr || !d->Providers.contains(provider)) {
			return;
		}
		const QList<SourceControl*> controls = provider->getOwnedSourceControls();
		for (SourceControl* control : controls) {
			d->untrackControl(control);
			emit sourceControlRemoved(control);
		}
		QObject::disconnect(provider, nullptr, this, nullptr);
		d->Providers.removeAll(provider);
		emit providerUnregistered(provider);
	}

	QList<SourceControlProvider*> SourceControlManager::getProviders() const {
		return d->Providers;
	}

	SourceControlProvider* SourceControlManager::getProvider(const QString& providerID) const {
		for (SourceControlProvider* provider : d->Providers) {
			if (provider->getModuleID() == providerID) {
				return provider;
			}
		}
		return nullptr;
	}

	void SourceControlManager::setWorkspaceRoot(const YSSCore::General::YSSURI& workspaceRoot) {
		if (d->WorkspaceRoot == workspaceRoot) {
			return;
		}
		d->WorkspaceRoot = workspaceRoot;
		emit workspaceRootChanged(workspaceRoot);
		const QList<SourceControlProvider*> providers = d->Providers;
		for (SourceControlProvider* provider : providers) {
			if (d->Providers.contains(provider)) {
				provider->onWorkspaceRootChanged(workspaceRoot);
			}
		}
	}

	YSSCore::General::YSSURI SourceControlManager::getWorkspaceRoot() const {
		return d->WorkspaceRoot;
	}

	QList<SourceControl*> SourceControlManager::getSourceControls() const {
		QList<SourceControl*> controls;
		for (SourceControlProvider* provider : d->Providers) {
			controls.append(provider->getOwnedSourceControls());
		}
		return controls;
	}

	SourceControl* SourceControlManager::getSourceControl(const QString& sourceControlID) const {
		for (SourceControlProvider* provider : d->Providers) {
			for (SourceControl* control : provider->getOwnedSourceControls()) {
				if (control->getSourceControlID() == sourceControlID) {
					return control;
				}
			}
		}
		return nullptr;
	}

	QList<SourceControl*> SourceControlManager::getSourceControlsForUri(const YSSCore::General::YSSURI& uri) const {
		QList<SourceControl*> controls;
		if (!uri.isValid()) {
			return controls;
		}
		for (SourceControlProvider* provider : d->Providers) {
			for (SourceControl* control : provider->getOwnedSourceControls()) {
				const YSSCore::General::YSSURI rootUri = control->getRootUri();
				if (rootUri.isValid() && uri.isUnder(rootUri)) {
					controls.append(control);
				}
			}
		}
		std::stable_sort(controls.begin(), controls.end(), [](const SourceControl* left, const SourceControl* right) {
			return left->getRootUri().toString().size() > right->getRootUri().toString().size();
			});
		return controls;
	}

	SourceControl* SourceControlManager::getSourceControlForUri(const YSSCore::General::YSSURI& uri) const {
		const QList<SourceControl*> controls = getSourceControlsForUri(uri);
		return controls.isEmpty() ? nullptr : controls.first();
	}

	QList<SourceControlResourceState> SourceControlManager::getResourceStatesForUri(const YSSCore::General::YSSURI& uri) const {
		QList<SourceControlResourceState> states;
		for (SourceControl* control : getSourceControlsForUri(uri)) {
			for (const SourceControlResourceGroup& group : control->getResourceGroups()) {
				for (const SourceControlResourceState& state : group.getResourceStates()) {
					if (state.getUri() == uri) {
						states.append(state);
					}
				}
			}
		}
		return states;
	}

	SourceControlDecoration SourceControlManager::getDecorationForUri(const YSSCore::General::YSSURI& uri) const {
		SourceControlDecoration result;
		DecorationMergeState mergeState;
		for (const SourceControlResourceState& state : getResourceStatesForUri(uri)) {
			mergeDecoration(result, mergeState, state.getDecoration());
		}
		return result;
	}

	SourceControlDecoration SourceControlManager::getAggregatedDecorationForUri(const YSSCore::General::YSSURI& uri) const {
		SourceControlDecoration result;
		if (!uri.isValid()) {
			return result;
		}
		QList<RankedDecoration> decorations;
		for (SourceControl* control : getSourceControls()) {
			for (const SourceControlResourceGroup& group : control->getResourceGroups()) {
				for (const SourceControlResourceState& state : group.getResourceStates()) {
					if (!state.getUri().isUnder(uri)) {
						continue;
					}
					const SourceControlDecoration decoration = state.getDecoration();
					if (decoration.isEmpty()) {
						continue;
					}
					RankedDecoration ranked;
					ranked.Priority = changePriority(state);
					ranked.Decoration = decoration;
					decorations.append(ranked);
				}
			}
		}
		std::stable_sort(decorations.begin(), decorations.end(),
			[](const RankedDecoration& left, const RankedDecoration& right) {
				return left.Priority > right.Priority;
			});
		DecorationMergeState mergeState;
		for (const RankedDecoration& ranked : decorations) {
			mergeDecoration(result, mergeState, ranked.Decoration);
		}
		return result;
	}

	bool SourceControlManager::executeAction(SourceControl* sourceControl, const QString& actionID, const QList<SourceControlResourceState>& resources) {
		if (sourceControl == nullptr) {
			return false;
		}
		return sourceControl->executeAction(actionID, resources);
	}

	SourceControlContentReply* SourceControlManager::requestOriginalContent(const YSSCore::General::YSSURI& uri, const QString& revisionID) {
		SourceControl* control = getSourceControlForUri(uri);
		if (control == nullptr) {
			return nullptr;
		}
		return control->requestOriginalContent(uri, revisionID);
	}

	SourceControlHistoryReply* SourceControlManager::requestHistory(const YSSCore::General::YSSURI& uri, const QString& fromRevisionID, quint32 maxCount) {
		SourceControl* control = getSourceControlForUri(uri);
		if (control == nullptr) {
			return nullptr;
		}
		return control->requestHistory(uri, fromRevisionID, maxCount);
	}
}
