#ifndef YSSCore_General_private_YSSUnifiedFileSystem_p_h
#define YSSCore_General_private_YSSUnifiedFileSystem_p_h
#include "General/YSSUnifiedFileSystem.h"
#include "YSSCoreCompileMacro.h"
#include <Network/SshSession.h>
#include <Network/SshTypes.h>
#include <QtCore/qhash.h>
#include <QtCore/qobject.h>
#include <tuple>
// Forward declarations
namespace YSSCore::General {
	class YSSLocalFileSystemProviderPrivate;
	class YSSSshFileSystemProviderPrivate;
}
// Main
namespace YSSCore::General {
	class YSSUnifiedFileSystemProvider : public QObject {
		Q_OBJECT;
		friend class YSSUnifiedFileSystem;
		friend class YSSUnifiedFileSystemPrivate;
		friend class YSSFileSystemReply;
	public:
		enum BackendAbility {
			NoBackendAbility = 0x00,
			NativeCopy = 0x01,
			NativeMove = 0x02,
			DirectoryWatch = 0x04,
			FileWatch = 0x08,
		};
		Q_DECLARE_FLAGS(BackendAbilities, BackendAbility)
	signals:
		void started(quint64 id);
		void progressed(quint64 id, qint64 transferred, qint64 total);
		void finished(quint64 id, bool ok);
		void watchedDirectoryChanged(const YSSURI& uri);
		void watchedFileChanged(const YSSURI& uri);
	public:
		YSSUnifiedFileSystemProvider(QObject* parent = nullptr);
		virtual ~YSSUnifiedFileSystemProvider();
	public:
		virtual YSSUnifiedFileSystem::Capabilities getCapabilities(const YSSURI& uri) const = 0;
		virtual bool isReady() const = 0;
		virtual void execute(const YSSFileSystemRequest& request, const std::tuple<qint64, qint64>& range,
			YSSFileSystemReply* reply) = 0;
	public:
		BackendAbilities getBackendAbilities() const;
		bool hasBackendAbility(BackendAbility ability) const;
	protected:
		void setBackendAbilities(BackendAbilities abilities);
	public:
		virtual bool watchDirectory(const YSSURI& uri, YSSFileError* error);
		virtual bool unwatchDirectory(const YSSURI& uri);
		virtual QList<YSSURI> getWatchedDirectories() const;
	public:
		virtual bool watchFile(const YSSURI& uri, YSSFileError* error);
		virtual bool unwatchFile(const YSSURI& uri);
		virtual QList<YSSURI> getWatchedFiles() const;
	protected:
		BackendAbilities Abilities = NoBackendAbility;
		QHash<quint64, YSSFileSystemReply*> LiveReplies;
		void registerReply(YSSFileSystemReply* reply);
		YSSFileSystemReply* liveReply(quint64 id) const;
		virtual void onReplyDestroyed(quint64 id);
	protected:
		void markStarted(quint64 id);
		void reportProgress(quint64 id, qint64 transferred, qint64 total);
		void complete(quint64 id, YSSFileSystemReply* reply, const QByteArray& data,
			const QList<YSSFileEntry>& entries, const YSSFileAttributes& attributes,
			qint64 bytesTransferred, qint64 totalBytes = -1);
		void fail(quint64 id, YSSFileSystemReply* reply, const YSSFileError& error);
	};
	Q_DECLARE_OPERATORS_FOR_FLAGS(YSSUnifiedFileSystemProvider::BackendAbilities)

	class YSSLocalFileSystemProvider : public YSSUnifiedFileSystemProvider {
		Q_OBJECT;
		friend class YSSLocalFileSystemProviderPrivate;
	public:
		YSSLocalFileSystemProvider(QObject* parent = nullptr);
		virtual ~YSSLocalFileSystemProvider();
	public:
		virtual YSSUnifiedFileSystem::Capabilities getCapabilities(const YSSURI& uri) const override;
		virtual bool isReady() const override;
		virtual void execute(const YSSFileSystemRequest& request, const std::tuple<qint64, qint64>& range,
			YSSFileSystemReply* reply) override;
	public:
		virtual bool watchDirectory(const YSSURI& uri, YSSFileError* error) override;
		virtual bool unwatchDirectory(const YSSURI& uri) override;
		virtual QList<YSSURI> getWatchedDirectories() const override;
	public:
		virtual bool watchFile(const YSSURI& uri, YSSFileError* error) override;
		virtual bool unwatchFile(const YSSURI& uri) override;
		virtual QList<YSSURI> getWatchedFiles() const override;
	protected:
		void runRequest(const YSSFileSystemRequest& request, const std::tuple<qint64, qint64>& range,
			quint64 id);
		void deliverResult(quint64 id);
		void ensureWatcher();
		void onWatchedDirectoryChanged(const QString& path);
		void onWatchedFileChanged(const QString& path);
		void flushWatchedPaths();
		void recheckMissingWatchedPaths();
	private:
		YSSLocalFileSystemProviderPrivate* d;
	};

	class YSSSshFileSystemProvider : public YSSUnifiedFileSystemProvider {
		Q_OBJECT;
		friend class YSSSshFileSystemProviderPrivate;
	signals:
		void readyChanged(bool ready);
		void connectFinished(bool ok, const QString& message);
		void disconnected(bool expected);
		void hostKeyAccepted(const Visindigo::Network::SshHostKeyInfo& info);
		void hostKeyRejected(const Visindigo::Network::SshHostKeyInfo& info);
		void connectionRequired();
	public:
		YSSSshFileSystemProvider(QObject* parent = nullptr);
		virtual ~YSSSshFileSystemProvider();
	public:
		virtual YSSUnifiedFileSystem::Capabilities getCapabilities(const YSSURI& uri) const override;
		virtual bool isReady() const override;
		virtual void execute(const YSSFileSystemRequest& request, const std::tuple<qint64, qint64>& range,
			YSSFileSystemReply* reply) override;
	public:
		bool setConnectConfig(const Visindigo::Network::SshConnectConfig& config);
		Visindigo::Network::SshConnectConfig getConnectConfig() const;
		bool isConfigured() const;
		void connect();
		void disconnect();
	private:
		YSSSshFileSystemProviderPrivate* d;
	};
}
#endif // YSSCore_General_private_YSSUnifiedFileSystem_p_h
