#include <algorithm>
#include <functional>
#include <QtCore/qdatetime.h>
#include <QtCore/qdir.h>
#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qmetaobject.h>
#include <QtCore/qpair.h>
#include <QtCore/qstring.h>
#include <General/Log.h>
#include <General/Plugin.h>
#include <General/Version.h>
#include <General/VirtualStorage.h>
#include <Utility/FileOperation.h>
#include <Utility/FileUtility.h>
#include <Utility/JsonConfig.h>
#include "Editor/DebugServerManager.h"
#include "Editor/VirtualFilePath.h"
#include "General/YSSLogger.h"
#include "General/YSSProject.h"
#include "General/YSSUnifiedFileSystem.h"
namespace YSSCore::General {
	class YSSProjectPrivate {
		friend class YSSProject;
	protected:
		YSSProject* q = nullptr;
		static const Visindigo::General::Version ProjectVersion;
		static const QMap<Visindigo::General::Version, std::tuple<Visindigo::General::Version, Visindigo::General::Version>> ProjectVersionRange;
		static YSSProject* CurrentProject;
		// 远端项目里记录本机绝对路径时使用的占位前缀，见 uriToStr 的说明。
		static const QString RemoteLocalPrefix;
		Visindigo::Utility::JsonConfig ProjectConfig;
		YSSURI ConfigPath;
		bool Loaded = false;
		bool Saving = false;
		// 写入进行中再次请求保存时不排队多条请求，只记下"结束后还要再写一次"。
		bool SavePending = false;
		YSSProject::LoadError LastLoadError = YSSProject::LoadError::None;
		Visindigo::Utility::VirtualStorage* BackupStorage = nullptr;
		qint32 BackupMaxCount = 50;

		~YSSProjectPrivate() {
			if (BackupStorage != nullptr) {
				delete BackupStorage;
			}
		}

		YSSProject::LoadError applyProjectConfigData(const YSSURI& configPath, const QByteArray& data) {
			if (ProjectConfig.parse(QString::fromUtf8(data)).error != QJsonParseError::NoError) {
				yErrorF << "Failed to parse project config: " << configPath.toString();
				Loaded = false;
				LastLoadError = YSSProject::LoadError::ParseError;
				return LastLoadError;
			}
			const QStringList crucialKeys = {
				"Project.Name",
				"Project.CreateTime",
				"Project.LastModifyTime",
				"Project.Version",
				"Project.DebugServerID",
				"Project.Description",
				"Project.IconPath"
			};
			for (const QString& key : crucialKeys) {
				if (!ProjectConfig.contains(key)) {
					yErrorF << "Project config missing crucial key: " << key
						<< ", config: " << configPath.toString();
					Loaded = false;
					LastLoadError = YSSProject::LoadError::InvalidConfig;
					return LastLoadError;
				}
			}
			ConfigPath = configPath;
			Loaded = true;
			LastLoadError = YSSProject::LoadError::None;
			return YSSProject::LoadError::None;
		}

		void emitLoadFailed(YSSProject::LoadError error) {
			Loaded = false;
			LastLoadError = error;
			emit q->projectLoadFailed(error);
		}

		void tryOpenFolderCandidate(const YSSURI& folder, qint32 candidateIndex) {
			static const QStringList CandidateNames = { QStringLiteral("project.yssp"), QStringLiteral("yssproj.json") };
			if (candidateIndex >= CandidateNames.size()) {
				QString name = folder.getFileName();
				if (name.isEmpty() && folder.isLocal()) {
					name = QDir::toNativeSeparators(QDir::cleanPath(folder.getLocalPath()));
				}
				if (name.isEmpty()) {
					name = folder.toString();
				}
				if (name.isEmpty()) {
					name = QStringLiteral("Untitled Project");
				}
				if (!q->initConfig(folder, name)) {
					emitLoadFailed(YSSProject::LoadError::InvalidUri);
					return;
				}
				const YSSURI configPath = folder.resolve(QStringLiteral("project.yssp"));
				QObject::connect(q, &YSSProject::projectSaved, q, [this]() {
					Loaded = true;
					LastLoadError = YSSProject::LoadError::None;
					emit q->projectLoaded();
				}, Qt::SingleShotConnection);
				QObject::connect(q, &YSSProject::projectSaveFailed, q, [this]() {
					ConfigPath = YSSURI();
					emitLoadFailed(YSSProject::LoadError::SaveFailed);
				}, Qt::SingleShotConnection);
				q->saveProject(configPath);
				return;
			}
			const YSSURI configPath = folder.resolve(CandidateNames.at(candidateIndex));
			YSSFileSystemReply* reply = YSSUnifiedFileSystem::getInstance()->read(configPath);
			if (reply == nullptr) {
				yErrorF << "Failed to request project config: " << configPath.toString();
				emitLoadFailed(YSSProject::LoadError::ReadFailed);
				return;
			}
			auto applyResult = [this, folder, candidateIndex, configPath](const YSSFileError& fileError, const QByteArray& data) {
				if (fileError.isError()) {
					if (fileError.getType() == YSSFileError::ErrorType::NotFound) {
						tryOpenFolderCandidate(folder, candidateIndex + 1);
						return;
					}
					yErrorF << "Failed to read project config: " << configPath.toString()
						<< ", error: " << fileError.toString();
					emitLoadFailed(YSSProject::LoadError::ReadFailed);
					return;
				}
				const YSSProject::LoadError error = applyProjectConfigData(configPath, data);
				if (error != YSSProject::LoadError::None) {
					emitLoadFailed(error);
					return;
				}
				emit q->projectLoaded();
			};
			QObject::connect(reply, &YSSFileSystemReply::finished, q, [applyResult, reply]() {
				applyResult(reply->getError(), reply->getData());
			});
			if (reply->isFinished()) {
				const YSSFileError fileError = reply->getError();
				const QByteArray data = reply->getData();
				QMetaObject::invokeMethod(q, [applyResult, fileError, data]() {
					applyResult(fileError, data);
				}, Qt::QueuedConnection);
			}
		}

		void updateLastModifyTime() {
			ProjectConfig.setString("Project.LastModifyTime", QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
		}

		/*
			读取全部"文件打开方式偏好"记录，返回 (已存储路径, 文件服务 ID)。

			记录以 \c{FilePreferredFileServers.filePath.N} / \c{.serverID.N} 两条等长数组存放。
			这里按实际存在的索引名遍历，不假设索引连续——旧版本删除中间项会在索引上留下空洞，
			按 \c{size()} 推算新索引会撞上已有记录，把别人的偏好覆盖掉。
		*/
		QList<QPair<QString, QString>> preferredFileServerEntries() const {
			QList<QPair<QString, QString>> entries;
			const QStringList indexes = ProjectConfig.keys("FilePreferredFileServers.filePath");
			for (const QString& index : indexes) {
				entries.append({ ProjectConfig.getString("FilePreferredFileServers.filePath." + index),
					ProjectConfig.getString("FilePreferredFileServers.serverID." + index) });
			}
			return entries;
		}

		// 整体重写偏好记录，索引重新从 0 连续排列；为空时移除整个节点。
		void writePreferredFileServerEntries(const QList<QPair<QString, QString>>& entries) {
			ProjectConfig.remove("FilePreferredFileServers");
			for (int i = 0; i < entries.size(); ++i) {
				ProjectConfig.setString("FilePreferredFileServers.filePath." + QString::number(i), entries.at(i).first);
				ProjectConfig.setString("FilePreferredFileServers.serverID." + QString::number(i), entries.at(i).second);
			}
		}

		/*
			读取全部按文件保存的运行时配置，返回 (已存储路径, 配置数据)。

			使用对象数组而不是把路径直接当作键，是因为 JsonConfig 用句点分隔路径，
			而文件路径和虚拟文件参数里都可能含有句点。
		*/
		QList<QPair<QString, Visindigo::Utility::JsonConfig>> fileConfigEntries() const {
			QList<QPair<QString, Visindigo::Utility::JsonConfig>> entries;
			for (const Visindigo::Utility::JsonConfig& item : ProjectConfig.getArray("FileConfigs")) {
				const QString storedPath = item.getString("Uri");
				if (storedPath.isEmpty()) {
					continue;
				}
				entries.append({ storedPath, item.getObject("Config") });
			}
			return entries;
		}

		// 整体重写按文件保存的运行时配置；为空时移除整个节点。
		void writeFileConfigEntries(const QList<QPair<QString, Visindigo::Utility::JsonConfig>>& entries) {
			if (entries.isEmpty()) {
				ProjectConfig.remove("FileConfigs");
				return;
			}
			QList<Visindigo::Utility::JsonConfig> array;
			for (const auto& entry : entries) {
				Visindigo::Utility::JsonConfig item;
				item.setString("Uri", entry.first);
				item.setObject("Config", entry.second);
				array.append(item);
			}
			ProjectConfig.setArray("FileConfigs", array);
		}

		/*
			项目文件夹，即配置文件所在目录。ConfigPath 无效时返回无效 URI。
		*/
		YSSURI projectFolder() const {
			return ConfigPath.parent();
		}

		/*
			项目缓存目录 \c{.yss}。它跟随项目所在的后端：本地项目就是本地目录，
			远端项目就是远端主机上的同名目录。
		*/
		YSSURI yssDir() const {
			const YSSURI folder = projectFolder();
			if (not folder.isValid()) {
				return YSSURI();
			}
			return folder.resolve(".yss");
		}

		/*
			缓存目录的本地路径。备份库是本地 SQLite 文件，只能落在本机，
			因此远端项目暂时拿不到它。
		*/
		QString yssDirLocalPath() const {
			const YSSURI dir = yssDir();
			if (not dir.isLocal()) {
				return QString();
			}
			return dir.getLocalPath();
		}

		void ensureYssDir() const {
			const QString path = yssDirLocalPath();
			if (path.isEmpty()) {
				return;
			}
			if (!Visindigo::Utility::FileUtility::isDirExist(path)) {
				Visindigo::Utility::FileUtility::createDir(path);
			}
		}

		Visindigo::Utility::VirtualStorage* getBackupStorage() {
			if (BackupStorage == nullptr) {
				ensureYssDir();
				const QString dir = yssDirLocalPath();
				if (dir.isEmpty()) {
					yErrorF << "Project backup storage needs a local project folder, current path: "
						<< ConfigPath.toString();
					return nullptr;
				}
				BackupStorage = new Visindigo::Utility::VirtualStorage(dir + "/backup.db");
			}
			return BackupStorage;
		}

		/*
			关闭并销毁 \a storage，删除对应数据库文件，然后重建新的空库。
		*/
		void resetStorage(Visindigo::Utility::VirtualStorage*& storage,
			const QString& dbFileName) {
			if (storage != nullptr) {
				delete storage;
				storage = nullptr;
			}
			const QString dir = yssDirLocalPath();
			if (dir.isEmpty()) {
				yErrorF << "Project backup storage needs a local project folder, current path: "
					<< ConfigPath.toString();
				return;
			}
			QString dbPath = dir + "/" + dbFileName;
			QFile::remove(dbPath);
			storage = new Visindigo::Utility::VirtualStorage(dbPath);
		}

		/*
			两个 URI 是否指向同一个 SSH 连接身份（user@host:port）。
		*/
		static bool sameAuthority(const YSSURI& left, const YSSURI& right) {
			const std::optional<Visindigo::Network::SshPath> leftPath = left.getSshPath();
			const std::optional<Visindigo::Network::SshPath> rightPath = right.getSshPath();
			if (not leftPath or not rightPath) {
				return false;
			}
			return leftPath->getAuthority() == rightPath->getAuthority();
		}

		/*
			\a uri 相对 \a folder 的存储形式。
		*/
		static QString relativeTo(const YSSURI& uri, const YSSURI& folder) {
			const QString relative = uri.relativePathTo(folder);
			if (relative.isEmpty()) {
				return QStringLiteral("./");
			}
			return QStringLiteral("./") + relative;
		}

		/*
			把 \a uri 转换成项目配置文件中的存储形式。

			ConfigPath 为本地路径时：
			\list
			\li 落在项目文件夹内的路径记作 \c{./相对路径}；
			\li 其余本地路径记作本地绝对路径；
			\li 远端路径记作 \c{ssh://} 远程绝对路径。
			\endlist

			ConfigPath 为远端路径时：
			\list
			\li 与之同一 authority 的远端路径按上面的本地规则处理，即项目文件夹内记
				\c{./相对路径}，否则记远端绝对路径；
			\li 其它 authority 的远端路径记作远程绝对路径；
			\li 本地路径加上 RemoteLocalPrefix 前缀后记录，表示"执行保存的这台
				机器上的绝对路径"。
			\endlist

			虚拟文档与 QRC 资源没有项目文件夹语义，始终原样记录。
		*/
		QString uriToStr(const YSSURI& uri) const {
			if (not uri.isValid()) {
				return QString();
			}
			if (uri.isVirtual() or uri.isResource()) {
				return uri.toString();
			}
			const YSSURI folder = projectFolder();
			const bool inProject = folder.isValid() and uri.isUnder(folder);
			if (not ConfigPath.isRemote()) {
				if (uri.isRemote()) {
					return uri.toString();
				}
				return inProject ? relativeTo(uri, folder) : uri.getPath();
			}
			// ConfigPath 为远端
			if (uri.isRemote()) {
				if (sameAuthority(uri, ConfigPath) and inProject) {
					return relativeTo(uri, folder);
				}
				return uri.toString();
			}
			return RemoteLocalPrefix + uri.getPath();
		}

		/*
			uriToStr() 的逆过程。

			\c{./} 开头的文本按项目文件夹解析，因此 ConfigPath 为远端时得到同一个
			authority 的远端 URI；其余文本交给 YSSURI::fromString()。带
			RemoteLocalPrefix 前缀的文本会被还原成本机绝对路径——无论当前
			ConfigPath 是本地还是远端：配置文件里写着"某台机器的本机路径"，在本机
			打开时指的就是同一个本机路径。

			0.18.0 之前的项目把项目内路径记作不带 \c{./} 的相对路径，这种文本同样
			按项目文件夹解析，保证旧项目仍然指向原来的位置。
		*/
		YSSURI strToUri(const QString& text) const {
			if (text.isEmpty()) {
				return YSSURI();
			}
			if (text.startsWith(RemoteLocalPrefix)) {
				return YSSURI::fromLocalPath(text.mid(RemoteLocalPrefix.size()));
			}
			if (text.startsWith(QStringLiteral("./"))) {
				const YSSURI folder = projectFolder();
				if (not folder.isValid()) {
					return YSSURI();
				}
				const QString relative = text.mid(2);
				return relative.isEmpty() ? folder : folder.resolve(relative);
			}
			const YSSURI parsed = YSSURI::fromString(text);
			// 0.18.0 之前项目内路径记作不带 "./" 的相对路径，这里按项目文件夹解析，
			// 保证旧项目打开后图标、打开文件列表等仍然指向原来的位置。
			if (parsed.isLocal() and not QFileInfo(text).isAbsolute()) {
				const YSSURI folder = projectFolder();
				if (folder.isValid()) {
					return folder.resolve(text);
				}
			}
			return parsed;
		}

		/*
			读取一个路径列表节点，其中每项都是 uriToStr() 的产物。
		*/
		QList<YSSURI> readUriList(const QString& key) const {
			QList<YSSURI> files;
			const QStringList keys = ProjectConfig.keys(key);
			for (const QString& itemKey : keys) {
				const YSSURI uri = strToUri(ProjectConfig.getString(key + "." + itemKey));
				if (uri.isValid()) {
					files.append(uri);
				}
			}
			return files;
		}

		/*
			写入一条编辑器焦点文件记录。传入无效 URI 表示清空。

			只负责修改项目配置数据，不会切换编辑器焦点；键名由调用方决定，
			供 FocusedFile 与 FocusedFileNotTool 两条独立记录复用。
		*/
		void writeFocusedFile(const QString& key, const YSSURI& uri) {
			if (not uri.isValid()) {
				ProjectConfig.setString(key, "");
				return;
			}
			// 虚拟文档没有文件系统实体；只有本机路径能同步探查存在性，远端 URI 由打开它的
			// FileServer 保证存在（isFile() 对 ssh:// 恒为 false，不能拿来当校验）。
			if (uri.isLocal() and not uri.isFile()) {
				yErrorF << "Focused file does not exist:" << uri.toString();
				return;
			}
			ProjectConfig.setString(key, uriToStr(uri));
		}

		/*
			将路径中的 "." 替换为 "|"（Windows 路径非法字符），
			避免 JsonConfig 的 "." 键分隔符误切路径段。
			由于 "|" 不会出现在任何合法项目路径中，转换完全可逆。
		*/
		static QString escapeDots(const QString& path) {
			QString result = path;
			result.replace(QLatin1Char('.'), QLatin1Char('|'));
			return result;
		}

		/*
			构造备份虚拟路径：
			escapedPath/yyyyMMdd_hh_mm_ss.ext
		*/
		static QString backupVirtualPath(const QString& inProjRelativePth,
			const QDateTime& time,
			const QString& extension) {
			QString folder = escapeDots(inProjRelativePth);
			QString ts = time.toString("yyyyMMdd_hh_mm_ss");
			return folder + "/" + ts + "." + extension;
		}

		/*
			构造回收站虚拟路径：同备份路径规则。
		*/
		static QString trashVirtualPath(const QString& inProjRelativePth,
			const QDateTime& time,
			const QString& extension) {
			return backupVirtualPath(inProjRelativePth, time, extension);
		}

		/*
			从备份虚拟路径的文件名中解析出 QDateTime。
			文件名格式：yyyyMMdd_hh_mm_ss.ext
		*/
		static QDateTime parseTimestampFromName(const QString& fileName) {
			// 取第一个 '.' 之前的部分尝试解析
			int dotPos = fileName.indexOf(QLatin1Char('.'));
			QString tsPart = (dotPos >= 0) ? fileName.left(dotPos) : fileName;
			return QDateTime::fromString(tsPart, "yyyyMMdd_hh_mm_ss");
		}

		/*
			获取给定路径的原始扩展名（不含点）。
		*/
		static QString fileExtension(const QString& path) {
			int dotPos = path.lastIndexOf(QLatin1Char('.'));
			if (dotPos >= 0) {
				return path.mid(dotPos + 1);
			}
			return QString();
		}
	};

	YSSProject* YSSProjectPrivate::CurrentProject = nullptr;

	const QString YSSProjectPrivate::RemoteLocalPrefix = QStringLiteral("remote:///");

	const Visindigo::General::Version YSSProjectPrivate::ProjectVersion = Visindigo::General::Version(0, 2, 0);
	const QMap<Visindigo::General::Version, std::tuple<Visindigo::General::Version, Visindigo::General::Version>> YSSProjectPrivate::ProjectVersionRange = {
		{ Visindigo::General::Version(0, 1, 0), { Visindigo::General::Version(0, 13, 0), Visindigo::General::Version(0, 16, 3) } },
		{ Visindigo::General::Version(0, 2, 0), { Visindigo::General::Version(0, 17, 0), Visindigo::General::Version(0, 0, 0) } }
	};
	/*!
		\class YSSCore::General::YSSProject
		\brief 这个类代表YSS项目数据.
		\since YSS 0.13.0
		\inmodule YSSCore

		YSSProject类代表YSS项目数据。它是作为project.yssp文件的API操作以及读写使用，只负责数据操作，
		不负责在程序中充当一个关于项目各项内容更改时的数据集散中心。

		自YSS 0.18.0起，项目位置由 YSSURI 标识，因此本地项目与SSH远端项目使用同一套API。
		YSSProject是QObject派生类，因为读写都是异步的：loadProject() 不会同步返回结果，
		调用方需要连接 projectLoaded() / projectLoadFailed() 获取结论；
		saveProject() 同理，写盘期间 isSaving() 为 true，结束后由
		projectSaved() / projectSaveFailed() 通知。

		譬如，如果调用此类的setFocusedFile函数，它只会修改对应yssp文件中记录的数据，
		不会真的使YSS编辑器变更当前打开的文件。这个需求需要用户调用FileServerManager
		的changeFocusedFile信号进行。稍后，YSS会根据是否实际变更了打开的文件来读写YSSP。

		setFocusedFileNotTool与setFocusedFile类似，但它记录的是最后一个获得焦点的
		非工具文件，语义与FileServerManager的getCurrentFocusedFileEditWidgetNotTool一致。
		焦点落在工具页时，这条记录应保持最近一次聚焦的文档不变。

		YSSProject不是单例类，你可以根据需要在程序各个地方创建
		任意多的YSSProject示例，但YSSProject语义上只允许一个YSSProject作为
		“当前项目”，你可以通过getCurrentProject和setCurrentProject读写它。当前项目
		可以为nullptr，代表当前没有打开任何项目。

		要从本类直接初始化一个YSS项目，请参见initConfig函数的说明。
	*/

	/*!
		\fn YSSCore::General::YSSProject::projectAboutToSave()
		\since YSS 0.19.0

		项目即将保存、写入内容尚未确定时发出。接收方可以在此修改项目配置，
		修改会跟随本次保存一起写入项目文件。
	*/

	/*!
		\enum YSSCore::General::YSSProject::LoadError
		\since YSS 0.13.0

		\value None 没有错误。加载成功后 getLoadError() 返回此值。
		\value Unknown 未知的加载结果
		\value InvalidUri 传入的配置路径不是合法的URI
		\value NotFound 配置文件不存在
		\value ReadFailed 配置文件存在，但读取失败（权限、连接断开等）
		\value ParseError 项目的JSON格式有误
		\value InvalidConfig 项目的JSON格式无误，但配置无效
		\value SaveFailed 为文件夹初始化项目时写入 project.yssp 失败
	*/

	/*!
		\since YSS 0.17.0

		返回当前YSS版本下，预设的项目版本号。
	*/
	Visindigo::General::Version YSSProject::getCurrentProjectVersion() {
		return YSSProjectPrivate::ProjectVersion;
	}

	/*!
		\since YSS 0.17.0
		返回YSS项目版本兼容范围。

		如果返回的tuple中，第二个Version为0.0.0，代表没有上限。
	*/
	QMap<Visindigo::General::Version, std::tuple<Visindigo::General::Version, Visindigo::General::Version>> YSSProject::getProjectVersionRange() {
		return YSSProjectPrivate::ProjectVersionRange;
	}

	/*!
		\since YSS 0.13.0
		构造函数，创建一个空的项目。

		\a parent 父对象。
	*/
	YSSProject::YSSProject(QObject* parent) : QObject(parent) {
		d = new YSSProjectPrivate();
		d->q = this;
	}

	/*!
		\since YSS 0.13.0
		析构函数。

		析构时若仍有保存请求在途，写入本身不会被打断（数据已交给 UnifiedFileSystem），
		只是 projectSaved() / projectSaveFailed() 不会再发给这个对象。
	*/
	YSSProject::~YSSProject() {
		if (YSSProjectPrivate::CurrentProject == this) {
			YSSProjectPrivate::CurrentProject = nullptr;
		}
		delete d;
	}

	/*!
		\since YSS 0.13.0
		从 \a configPath 异步加载YSS项目。可以传入任意 scheme 的URI：本地文件、
		SSH远端文件或Qt资源。

		本函数立即返回，结果通过信号通知：
		\list
		\li 成功时发出 projectLoaded()，此时 getProjectPath() 为 \c{configPath}；
		\li 失败时发出 projectLoadFailed()，参数给出原因。
		\endlist

		失败时 isLoaded() 为 false，且不会修改已有的 getProjectPath()。
	*/
	void YSSProject::loadProject(const YSSURI& configPath) {
		if (not configPath.isValid()) {
			yErrorF << "Invalid project config uri:" << configPath.toString();
			d->Loaded = false;
			d->LastLoadError = LoadError::InvalidUri;
			emit projectLoadFailed(d->LastLoadError);
			return;
		}
		YSSFileSystemReply* reply = YSSUnifiedFileSystem::getInstance()->read(configPath);
		if (reply == nullptr) {
			yErrorF << "Failed to request project config: " << configPath.toString();
			d->Loaded = false;
			d->LastLoadError = LoadError::ReadFailed;
			emit projectLoadFailed(d->LastLoadError);
			return;
		}
		auto applyResult = [this, configPath](const YSSFileError& fileError, const QByteArray& data) {
			if (fileError.isError()) {
				d->Loaded = false;
				d->LastLoadError = (fileError.getType() == YSSFileError::ErrorType::NotFound)
					? LoadError::NotFound : LoadError::ReadFailed;
				yErrorF << "Failed to read project config: " << configPath.toString()
					<< ", error: " << fileError.toString();
				emit projectLoadFailed(d->LastLoadError);
				return;
			}
			const LoadError error = d->applyProjectConfigData(configPath, data);
			if (error != LoadError::None) {
				emit projectLoadFailed(error);
				return;
			}
			emit projectLoaded();
		};
		connect(reply, &YSSFileSystemReply::finished, this, [applyResult, reply]() {
			applyResult(reply->getError(), reply->getData());
		});
		// UFS 在未连接的 SSH 等场景会同步失败：reply 返回时 finished 已经发过，
		// 上面的连接不会再触发。转成一次排队回调补上结果，否则调用方永远等不到
		// projectLoaded()/projectLoadFailed()（历史项目列表会一直停在加载中）。
		// 排队而不是直接调用，保持"结果在事件循环里送达"的语义。
		if (reply->isFinished()) {
			const YSSFileError fileError = reply->getError();
			const QByteArray data = reply->getData();
			QMetaObject::invokeMethod(this, [applyResult, fileError, data]() {
				applyResult(fileError, data);
			}, Qt::QueuedConnection);
		}
	}

	/*!
		\since YSS 0.19.0
		\a folder 要作为项目打开或初始化的文件夹URI。

		将 \a folder 作为YSS项目打开。依次查找文件夹下的 \c{project.yssp} 与旧名
		\c{yssproj.json}：找到时按 loadProject() 的规则异步加载；项目配置已存在但读取、
		解析或校验失败时不会覆盖原文件，直接发出 projectLoadFailed()。

		若两个项目配置文件都不存在，则以文件夹名称作为项目名初始化一份默认配置，
		并在 \a folder 下写入 \c{project.yssp}。写入成功后发出 projectLoaded()，
		写入失败时发出 projectLoadFailed(SaveFailed)。

		本函数立即返回，结果在每个回调中通过 projectLoaded() / projectLoadFailed() 通知。
	*/
	void YSSProject::openProjectFolder(const YSSURI& folder) {
		if (not folder.isValid()) {
			yErrorF << "Invalid project folder uri:" << folder.toString();
			d->emitLoadFailed(LoadError::InvalidUri);
			return;
		}
		if (folder.isLocal()) {
			const QFileInfo info(folder.getLocalPath());
			if (not info.exists() or not info.isDir()) {
				yErrorF << "Project folder does not exist or is not a directory:" << folder.toString();
				d->emitLoadFailed(LoadError::NotFound);
				return;
			}
		}
		d->tryOpenFolderCandidate(folder, 0);
	}

	/*!
		\since YSS 0.13.0
		异步保存项目。

		\a configPath 默认为无效URI，代表在加载位置原地保存。如果传入其它值，
		就相当于另存为，之后的保存都会写到这里。

		本函数立即返回。写盘期间 isSaving() 为 true；若在写入结束前再次调用，
		不会重复排队，而是在当前写入结束后按最新内容再写一次。
		在写入内容确定之前会先发出 projectAboutToSave()，接收方可以借此更新项目配置。
		写盘结束发出 projectSaved() 或 projectSaveFailed()。
	*/
	void YSSProject::saveProject(const YSSURI& configPath) {
		if (configPath.isValid()) {
			d->ConfigPath = configPath;
		}
		if (not d->ConfigPath.isValid()) {
			yErrorF << "Project config path is not set, cannot save project";
			emit projectSaveFailed();
			return;
		}
		if (d->Saving) {
			d->SavePending = true;
			return;
		}
		d->Saving = true;
		d->SavePending = false;
		d->updateLastModifyTime();
		// 在序列化之前通知接收方，让它们写入的配置数据跟随这次保存一起落盘。
		emit projectAboutToSave();
		const QByteArray content = d->ProjectConfig.toString().toUtf8();
		YSSFileSystemReply* reply = YSSUnifiedFileSystem::getInstance()->write(d->ConfigPath, content);
		if (reply == nullptr) {
			yErrorF << "Failed to request project config write: " << d->ConfigPath.toString();
			d->Saving = false;
			emit projectSaveFailed();
			return;
		}
		auto finishSave = [this](const YSSFileError& fileError) {
			const bool ok = not fileError.isError();
			if (not ok) {
				yErrorF << "Failed to save project config: " << d->ConfigPath.toString()
					<< ", error: " << fileError.toString();
			}
			d->Saving = false;
			if (ok) {
				emit projectSaved();
			}
			else {
				emit projectSaveFailed();
			}
			if (d->SavePending) {
				d->SavePending = false;
				saveProject();
			}
		};
		connect(reply, &YSSFileSystemReply::finished, this, [finishSave, reply]() {
			finishSave(reply->getError());
		});
		// 只读后端、未连接的 SSH 会让 write() 在返回前就失败，此时 finished 早于
		// 上面的连接发出。必须排队补一次收尾：不补的话 Saving 永远为 true，关闭
		// 窗口时会一直等这笔写盘；而同步发 projectSaveFailed 又会被之后才连接的
		// 关闭流程漏掉，所以这里同样走一次事件循环。
		if (reply->isFinished()) {
			const YSSFileError fileError = reply->getError();
			QMetaObject::invokeMethod(this, [finishSave, fileError]() {
				finishSave(fileError);
			}, Qt::QueuedConnection);
		}
	}

	/*!
		\since YSS 0.13.0
		return 是否已加载（含由 initConfig() 初始化）了项目配置。

		这里只反映最近一次加载的结果；要拿到失败原因请用 getLoadError()。
	*/
	bool YSSProject::isLoaded() const {
		return d->Loaded;
	}

	/*!
		\since YSS 0.18.0
		return 是否有正在进行的项目保存。
	*/
	bool YSSProject::isSaving() const {
		return d->Saving;
	}

	/*!
		\since YSS 0.18.0
		return 最近一次 loadProject() 的结果；成功时为 LoadError::None。
	*/
	YSSProject::LoadError YSSProject::getLoadError() const {
		return d->LastLoadError;
	}

	/*!
		\since YSS 0.18.0
		在 \a folder 指定的文件夹初始化项目配置，名称为 \a name

		本函数只在内存里准备项目配置，并把配置路径设为 \c{folder/project.yssp}：
		不创建文件夹、不检查文件夹是否为空、也不写盘。

		\note 文件夹的创建与所有文件的写入都由调用方通过 YSSUnifiedFileSystem 完成，
		这样本地项目与远端项目走同一条路径。
		\note 初始化完成后调用方需要自行调用 saveProject() 把配置写到目标位置。

		return 是否成功初始化项目配置
	*/
	bool YSSProject::initConfig(const YSSURI& folder, const QString& name) {
		if (not folder.isValid()) {
			yErrorF << "Cannot init project config with invalid folder URI";
			return false;
		}
		d->ConfigPath = folder.resolve("project.yssp");
		d->ProjectConfig.setString("Project.Name", name);
		d->ProjectConfig.setString("Project.Description", "");
		d->ProjectConfig.setString("Project.IconPath", "");
		d->ProjectConfig.setString("Project.Version", getCurrentProjectVersion().toString());
		d->ProjectConfig.setString("Project.Author", "");
		d->ProjectConfig.setString("Project.DebugServerID", "");
		d->ProjectConfig.setString("Project.CreateTime", QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
		d->ProjectConfig.setString("Project.LastModifyTime", QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
		d->ProjectConfig.setStringList("Project.RequiredPlugins", QStringList());
		refreshLastModifyTime();
		d->Loaded = true;
		d->LastLoadError = LoadError::None;
		return true;
	}

	/*!
		\since YSS 0.18.0
		return 整份项目配置的副本。

		项目模板用它把准备好的配置导出给调用方，调用方再通过 setYSSProjectContent()
		设置到新建的 YSSProject 上。本函数不写盘。
	*/
	Visindigo::Utility::JsonConfig YSSProject::getYSSProjectContent() const {
		return d->ProjectConfig;
	}

	/*!
		\since YSS 0.18.0
		\a config 整份项目配置

		用 \a config 替换当前的项目配置。本函数不写盘，需要落盘时自行调用 saveProject()。
	*/
	void YSSProject::setYSSProjectContent(const Visindigo::Utility::JsonConfig& config) {
		d->ProjectConfig = config;
	}

	/*!
		\since YSS 0.13.0
		获得项目名称
	*/
	QString YSSProject::getProjectName() {
		return d->ProjectConfig.getString("Project.Name");
	}

	/*!
		\since YSS 0.13.0
		获得项目描述
	*/
	QString YSSProject::getProjectDescription() {
		return d->ProjectConfig.getString("Project.Description");
	}

	/*!
		\since YSS 0.13.0
		return 当前项目的文件夹路径。

		项目文件夹就是配置文件所在目录。返回的URI跟随项目位置：本地项目是本地目录，
		远端项目是远端主机上的目录。需要本地路径时请用 YSSURI::getLocalPath()。
	*/
	YSSURI YSSProject::getProjectFolder() {
		return d->projectFolder();
	}

	/*!
		\since YSS 0.17.0

		return 当前项目的缓存文件夹路径。

		缓存文件夹固定为项目文件夹下的 \c{.yss} 目录，用于存放项目自身的各种临时数据与缓存。
		它可能不存在（例如由更早版本创建的项目），此时调用方应当自行建立它。
	*/
	YSSURI YSSProject::getProjectCacheFolder() {
		return d->yssDir();
	}

	/*!
		\since YSS 0.13.0
		return 当前项目的配置文件路径。

		如果项目加载时是有效的，则返回项目配置文件的URI，否则返回无效URI。
	*/
	YSSURI YSSProject::getProjectPath() {
		return d->ConfigPath;
	}

	/*!
		\since YSS 0.13.0
		return 当前项目的图标路径。

		这个图标路径忠实返回项目文件设置的值，不管他
		是否真的有效，以及是什么格式的路径。
	*/
	YSSURI YSSProject::getProjectIconPath() {
		return d->strToUri(d->ProjectConfig.getString("Project.IconPath"));
	}

	/*!
		\since YSS 0.13.0
		return 项目作者设置。
	*/
	QString YSSProject::getProjectAuthor() {
		return d->ProjectConfig.getString("Project.Author");
	}

	/*!
		\since YSS 0.13.0
		设置项目名称为 \a name
	*/
	void YSSProject::setProjectName(const QString& name) {
		d->ProjectConfig.setString("Project.Name", name);
	}

	/*!
		\since YSS 0.13.0
		设置项目描述为 \a description
	*/
	void YSSProject::setProjectDescription(const QString& description) {
		d->ProjectConfig.setString("Project.Description", description);
	}

	/*!
		\since YSS 0.13.0
		设置项目图标路径为 \a iconPath

		路径按 \c{uriToStr()} 的规则记录：落在项目文件夹内的图标存成相对路径，
		因此项目整体搬迁后依然有效。
	*/
	void YSSProject::setProjectIconPath(const YSSURI& iconPath) {
		d->ProjectConfig.setString("Project.IconPath", d->uriToStr(iconPath));
	}

	/*!
		\since YSS 0.13.0
		设置项目作者为 \a author
	*/
	void YSSProject::setProjectAuthor(const QString& author) {
		d->ProjectConfig.setString("Project.Author", author);
	}

	/*!
		\since YSS 0.13.0
		return 项目创建时间
	*/
	QDateTime YSSProject::getProjectCreateTime() {
		return QDateTime::fromString(d->ProjectConfig.getString("Project.CreateTime"), "yyyy-MM-dd hh:mm:ss");
	}

	/*!
		\since YSS 0.13.0
		return 项目上次修改时间
	*/
	QDateTime YSSProject::getProjectLastModifyTime() {
		return QDateTime::fromString(d->ProjectConfig.getString("Project.LastModifyTime"), "yyyy-MM-dd hh:mm:ss");
	}

	/*!
		\since YSS 0.13.0
		return 项目设置的调试服务器ID。

		由于YSS项目目前假定只面向那些编码项目，而编码项目
		或多或少需要调试功能，因此提供了这个API。
	*/
	QString YSSProject::getProjectDebugServerID() {
		return d->ProjectConfig.getString("Project.DebugServerID");
	}

	/*!
		\since YSS 0.13.0
		设置项目的调试服务器ID为 \a id

		由于YSS项目目前假定只面向那些编码项目，而编码项目
		或多或少需要调试功能，因此提供了这个API。
	*/
	void YSSProject::setProjectDebugServerID(const QString& id) {
		d->ProjectConfig.setString("Project.DebugServerID", id);
		emit YSSCore::Editor::DebugServerManager::getInstance()->projectDebugServerChanged(id);
	}

	/*!
		\since YSS 0.13.0
		return 项目的版本号。从initConfig初始化时，默认初始化为0.1.
	*/
	Visindigo::General::Version YSSProject::getProjectVersion() {
		return Visindigo::General::Version(d->ProjectConfig.getString("Project.Version"));
	}

	/*!
		\since YSS 0.13.0
		return 项目中为指定插件 \a plugin 保存的配置数据。

		请注意，获取配置数据并修改后，需要通过saveProjectConfigForPlugin重新设置到项目里。
	*/
	Visindigo::Utility::JsonConfig YSSProject::getProjectConfigForPlugin(Visindigo::General::Plugin* plugin) {
		QString key = "MetaData." + plugin->getPluginID();
		return d->ProjectConfig.getObject(key);
	}

	/*!
		\since YSS 0.13.0
		return 项目中为指定插件 \a pluginID 保存的配置数据。这个重载是按插件ID而非指针索引的。

		请注意，获取配置数据并修改后，需要通过saveProjectConfigForPlugin重新设置到项目里。
	*/
	Visindigo::Utility::JsonConfig YSSProject::getProjectConfigForPlugin(const QString& pluginID) {
		QString key = "MetaData." + pluginID;
		return d->ProjectConfig.getObject(key);
	}

	/*!
		\since YSS 0.17.0

		return 项目中为树形布局保存的配置数据。这个配置数据是一个JsonConfig对象，包含了树形布局的相关设置。
	*/
	Visindigo::Utility::JsonConfig YSSProject::getTreeLayoutConfig() {
		return d->ProjectConfig.getObject("TreeLayout");
	}

	/*!
		\since YSS 0.17.0
		为树形布局设置配置数据。这个配置数据是一个JsonConfig对象，包含了树形布局的相关设置。

		\a config 树形布局配置数据。
	*/
	void YSSProject::setTreeLayoutConfig(const Visindigo::Utility::JsonConfig& config) {
		d->ProjectConfig.setObject("TreeLayout", config);
	}

	/*!
		\since YSS 0.17.0

		return 项目中是否有树形布局的配置数据。
	*/
	bool YSSProject::hasTreeLayoutConfig() {
		return d->ProjectConfig.contains("TreeLayout");
	}

	/*!
		\since YSS 0.19.0
		\a uri 文件身份。

		return 项目中为 \a uri 记录的运行时配置。没有记录时返回空的 JsonConfig。

		该配置由 FileEditWidget 在文件打开、关闭以及项目保存时自动维护，
		通常不需要外部直接调用。
	*/
	Visindigo::Utility::JsonConfig YSSProject::getFileConfig(const YSSURI& uri) const {
		if (not uri.isValid()) {
			return Visindigo::Utility::JsonConfig();
		}
		for (const auto& entry : d->fileConfigEntries()) {
			if (d->strToUri(entry.first) == uri) {
				return entry.second;
			}
		}
		return Visindigo::Utility::JsonConfig();
	}

	/*!
		\since YSS 0.19.0
		\a uri 文件身份。

		return 项目中是否为 \a uri 记录了运行时配置。
	*/
	bool YSSProject::hasFileConfig(const YSSURI& uri) const {
		if (not uri.isValid()) {
			return false;
		}
		for (const auto& entry : d->fileConfigEntries()) {
			if (d->strToUri(entry.first) == uri) {
				return true;
			}
		}
		return false;
	}

	/*!
		\since YSS 0.19.0
		\a uri 文件身份。
		\a config 要记录的运行时配置。传入空配置等同于 removeFileConfig()。

		为 \a uri 设置运行时配置。本函数只修改内存中的项目配置，
		需要落盘时由下一次 saveProject() 一并写入。
	*/
	void YSSProject::setFileConfig(const YSSURI& uri, const Visindigo::Utility::JsonConfig& config) {
		if (not uri.isValid()) {
			yErrorF << "Invalid URI, cannot set file config";
			return;
		}
		QList<QPair<QString, Visindigo::Utility::JsonConfig>> entries = d->fileConfigEntries();
		for (int i = 0; i < entries.size(); ++i) {
			if (d->strToUri(entries.at(i).first) == uri) {
				if (config.isEmpty("")) {
					entries.removeAt(i);
				}
				else {
					entries[i].second = config;
				}
				d->writeFileConfigEntries(entries);
				return;
			}
		}
		if (config.isEmpty("")) {
			return;
		}
		entries.append({ d->uriToStr(uri), config });
		d->writeFileConfigEntries(entries);
	}

	/*!
		\since YSS 0.19.0
		\a uri 文件身份。

		删除项目中为 \a uri 记录的运行时配置。文件关闭时由 FileEditWidget 自动调用。
	*/
	void YSSProject::removeFileConfig(const YSSURI& uri) {
		if (not uri.isValid()) {
			return;
		}
		QList<QPair<QString, Visindigo::Utility::JsonConfig>> entries = d->fileConfigEntries();
		for (int i = 0; i < entries.size(); ++i) {
			if (d->strToUri(entries.at(i).first) == uri) {
				entries.removeAt(i);
				d->writeFileConfigEntries(entries);
				return;
			}
		}
	}

	/*!
		\since YSS 0.13.0
		为指定插件 \a plugin 保存具有 \a config 的数据。

		它被存储在YSSP文件的MetaData节点下。
	*/
	void YSSProject::saveProjectConfigForPlugin(Visindigo::General::Plugin* plugin, const Visindigo::Utility::JsonConfig& config) {
		QString key = "MetaData." + plugin->getPluginID();
		d->ProjectConfig.setObject(key, config);
	}

	/*!
		\since YSS 0.13.0
		为指定插件 \a pluginID 保存具有 \a config 的数据。这个重载是按插件ID而非指针索引的。

		它被存储在YSSP文件的MetaData节点下。
	*/
	void YSSProject::saveProjectConfigForPlugin(const QString& pluginID, const Visindigo::Utility::JsonConfig& config) {
		QString key = "MetaData." + pluginID;
		d->ProjectConfig.setObject(key, config);
	}

	/*!
		\since YSS 0.13.0

		刷新项目的最后修改时间。它被直接刷新为调用此函数的时间。
	*/
	void YSSProject::refreshLastModifyTime() {
		d->ProjectConfig.setString("Project.LastModifyTime", QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
	}

	/*!
		\since YSS 0.13.0

		return 项目中编辑器当前打开的文件列表。本机文件、远端文件、虚拟文档、
		Qt 资源都以 YSSURI 返回，不再压平成字符串。

		这个函数不区分区域，它会自动检索所有区域的打开文件列表，返回所有文件。

		如果需要区分区域的版本，请使用getEditorOpenedFilesInArea函数。
	*/
	QList<YSSURI> YSSProject::getEditorOpenedFiles() {
		QList<YSSURI> files = d->readUriList("Editor.OpenedFiles");
		const QStringList extraKeys = d->ProjectConfig.keys("Editor.OpenedFilesExtra");
		for (const QString& areaID : extraKeys) {
			files.append(d->readUriList("Editor.OpenedFilesExtra." + areaID));
		}
		return files;
	}

	/*!
		\since YSS 0.17.0

		return 项目中编辑器当前打开的文件列表，按区域区分。元素为 YSSURI。
	*/
	QMap<QString, QList<YSSURI>> YSSProject::getEditorOpenedFilesInArea() {
		QMap<QString, QList<YSSURI>> areaFiles;
		areaFiles["0"] = d->readUriList("Editor.OpenedFiles");
		QStringList extraKeys = d->ProjectConfig.keys("Editor.OpenedFilesExtra");
		for (const QString& areaID : extraKeys) {
			QString realID = areaID;
			realID.remove(0, 2); // 去掉前缀 "s_"
			areaFiles[realID] = d->readUriList("Editor.OpenedFilesExtra." + areaID);
		}
		return areaFiles;
	}

	/*!
		\since YSS 0.17.0
		\a uri 编辑器打开的文件，可以是本机、远端、虚拟文档或 Qt 资源。
		\a areaID 编辑器打开文件所在的区域ID，默认为空字符串。

		向项目中添加一个编辑器打开的文件。如果这个文件落在项目文件夹内，则
		转换为相对路径存储，否则以绝对形式存储；具体规则见 \c{uriToStr()}。

		这个API和YSSCore::Editor::FileServerManager中的编辑器打开文件列表是分离的。
		它只是单纯地修改项目文件中的数据，告诉项目这个文件被打开了，但它并不会真的使编辑器打开这个文件。

		\note 在0.17.0支持多窗口之前，没有areaID参数。自0.17.0起，编辑器可能有多个窗口，每个窗口都有自己的打开文件列表。
		为了兼容考虑，如果areaID为空或"0"，则表示默认的主窗口，且继续保存在Editor.OpenedFiles节点下，如果areaID不为空且不为"0"，
		则表示其他窗口，保存到Editor.OpenedFilesExtra.<areaID>节点下。
	*/
	void YSSProject::addEditorOpenedFile(const YSSURI& uri, const QString& areaID) {
		if (not uri.isValid()) {
			yErrorF << "Invalid URI, cannot add to project opened files";
			return;
		}
		const QList<YSSURI> files = getEditorOpenedFiles();
		if (files.contains(uri)) {
			return;
		}
		const QString storedPath = d->uriToStr(uri);
		if (areaID.isEmpty() || areaID == "0") {
			d->ProjectConfig.setString("Editor.OpenedFiles." + QString::number(d->ProjectConfig.keys("Editor.OpenedFiles").size()), storedPath);
		}
		else {
			d->ProjectConfig.setString("Editor.OpenedFilesExtra.s_" + areaID + "." + QString::number(d->ProjectConfig.keys("Editor.OpenedFilesExtra.s_" + areaID).size()), storedPath);
		}
	}

	/*!
		\since YSS 0.17.0
		\a uri 编辑器打开的文件。
		\a fromID 编辑器打开文件所在的原区域ID，默认为空字符串。
		\a toID 编辑器打开文件所在的新区域ID，默认为空字符串。

		将项目中一个编辑器打开的文件从一个区域移动到另一个区域。如果fromID中没有此文件，则不会移动。
		如果fromID和toID相同，不做任何操作。
	*/
	void YSSProject::moveEditorOpenedFile(const YSSURI& uri, const QString& fromID, const QString& toID) {
		if (fromID == toID) {
			return;
		}
		if (not getEditorOpenedFiles().contains(uri)) {
			return;
		}
		removeEditorOpenedFile(uri);
		addEditorOpenedFile(uri, toID);
	}
	/*!
		\since YSS 0.13.0
		\a uris 编辑器打开的文件列表。

		有关其中每个文件的说明，请参见addEditorOpenedFile函数。

		这个API和YSSCore::Editor::FileServerManager中的编辑器打开文件列表是分离的。
		它只是单纯地修改项目文件中的数据，告诉项目这些文件被打开了，但它并不会真的使编辑器打开这些文件。

		这个函数将把所有文件都添加到默认区域。这个函数没有区分区域的能力。若要区分区域，请用setEditorOpenedFilesInArea函数。
	*/
	void YSSProject::setEditorOpenedFiles(const QList<YSSURI>& uris) {
		removeAllEditorOpenedFiles();
		for (const YSSURI& uri : uris) {
			addEditorOpenedFile(uri);
		}
	}

	/*!
		\since YSS 0.17.0
		\a urisInArea 编辑器打开的文件列表，按区域区分。

		有关其中每个文件的说明，请参见addEditorOpenedFile函数。

		这个API和YSSCore::Editor::FileServerManager中的编辑器打开文件列表是分离的。
		它只是单纯地修改项目文件中的数据，告诉项目这些文件被打开了，但它并不会真的使编辑器打开这些文件。
	*/
	void YSSProject::setEditorOpenedFilesInArea(const QMap<QString, QList<YSSURI>>& urisInArea) {
		removeAllEditorOpenedFiles();
		for (auto key : urisInArea.keys()) {
			for (const YSSURI& uri : urisInArea[key]) {
				addEditorOpenedFile(uri, key);
			}
		}
	}

	/*!
		\since YSS 0.13.0
		\a uri 编辑器打开的文件。

		移除项目中一个编辑器打开的文件。

		这个API和YSSCore::Editor::FileServerManager中的编辑器打开文件列表是分离的。
		它只是单纯地修改项目文件中的数据，告诉项目这个文件被关闭了，但它并不会真的使编辑器关闭这个文件。

		这个函数不区分区域，它会自动检索所有区域的打开文件列表，找到匹配的文件后移除。
	*/
	void YSSProject::removeEditorOpenedFile(const YSSURI& uri) {
		if (not getEditorOpenedFiles().contains(uri)) {
			return;
		}
		QString areaID = getFileAreaID(uri);
		if (areaID.isEmpty() || areaID == "0") {
			QStringList keys = d->ProjectConfig.keys("Editor.OpenedFiles");
			for (const QString& key : keys) {
				const YSSURI fileUri = d->strToUri(d->ProjectConfig.getString("Editor.OpenedFiles." + key));
				if (fileUri == uri) {
					d->ProjectConfig.remove("Editor.OpenedFiles." + key);
					break;
				}
			}
		}
		else {
			QStringList keys = d->ProjectConfig.keys("Editor.OpenedFilesExtra.s_" + areaID);
			for (const QString& key : keys) {
				const YSSURI fileUri = d->strToUri(d->ProjectConfig.getString("Editor.OpenedFilesExtra.s_" + areaID + "." + key));
				if (fileUri == uri) {
					d->ProjectConfig.remove("Editor.OpenedFilesExtra.s_" + areaID + "." + key);
					break;
				}
			}
		}
	}

	/*!
		\since YSS 0.13.0
		\a uri 编辑器聚焦的文件。

		设置项目中编辑器当前聚焦的文件。传入无效URI表示清空。

		这个API和YSSCore::Editor::FileServerManager::focusFile信号无关
		它只是单纯地修改项目文件中的数据，告诉项目这个文件被聚焦了，但它并不会真的使编辑器聚焦这个文件。

		如果你希望YSS更改聚焦的文件，应该使用上面提到的这个信号。
	*/
	void YSSProject::setFocusedFile(const YSSURI& uri) {
		d->writeFocusedFile("Editor.FocusedFile", uri);
	}

	/*!
		\since YSS 0.18.0
		\a uri 编辑器聚焦的非工具文件。

		设置项目中最后一个获得焦点的非工具文件。传入无效URI表示清空。

		这与 YSSCore::Editor::FileServerManager::getCurrentFocusedFileEditWidgetNotTool
		的语义一致：焦点落在工具页（isListAsTool() 为 true 的 FileServer）时，
		这里应保持最近一次聚焦的文档不变。

		和 setFocusedFile 一样，这个API只修改项目文件中的数据，不会真的使编辑器
		聚焦这个文件。
	*/
	void YSSProject::setFocusedFileNotTool(const YSSURI& uri) {
		d->writeFocusedFile("Editor.FocusedFileNotTool", uri);
	}

	/*!
		\since YSS 0.17.0

		\a uri 文件。

		return 指定文件所在的区域ID，如果文件不在任何区域中打开，则返回空字符串。
	*/
	QString YSSProject::getFileAreaID(const YSSURI& uri) {
		if (not uri.isValid()) {
			return QString();
		}
		if (d->ProjectConfig.contains("Editor.OpenedFiles")) {
			QStringList keys = d->ProjectConfig.keys("Editor.OpenedFiles");
			for (const QString& key : keys) {
				const YSSURI fileUri = d->strToUri(d->ProjectConfig.getString("Editor.OpenedFiles." + key));
				if (fileUri == uri) {
					return "0"; // 默认区域
				}
			}
		}
		if (d->ProjectConfig.contains("Editor.OpenedFilesExtra")) {
			QStringList areaKeys = d->ProjectConfig.keys("Editor.OpenedFilesExtra");
			for (const QString& areaID : areaKeys) {
				QStringList fileKeys = d->ProjectConfig.keys("Editor.OpenedFilesExtra." + areaID);
				for (const QString& key : fileKeys) {
					const YSSURI fileUri = d->strToUri(d->ProjectConfig.getString("Editor.OpenedFilesExtra." + areaID + "." + key));
					if (fileUri == uri) {
						QString realAreaID = areaID;
						realAreaID.remove(0, 2); // 去掉前缀 "s_"
						return realAreaID;
					}
				}
			}
		}
		return QString(); // 不在任何区域中
	}

	/*!
		\since YSS 0.13.0

		return 项目中编辑器当前聚焦的文件。没有聚焦文件时返回无效URI。
	*/
	YSSURI YSSProject::getFocusedFile() {
		return d->strToUri(d->ProjectConfig.getString("Editor.FocusedFile"));
	}

	/*!
		\since YSS 0.13.0

		return 项目中编辑器当前聚焦的文件的文件名（不带路径）。对于虚拟文件路径，返回虚拟文件路径的名称部分。对于真实文件路径，返回真实文件的文件名。
	*/
	QString YSSProject::getFocusedFileName() {
		return getFocusedFile().getFileName();
	}

	/*!
		\since YSS 0.18.0

		return 项目中最后一个获得焦点的非工具文件。没有记录时返回无效URI。

		这与 YSSCore::Editor::FileServerManager::getCurrentFocusedFileEditWidgetNotTool
		的语义一致，不会包含工具页。
	*/
	YSSURI YSSProject::getFocusedFileNotTool() {
		return d->strToUri(d->ProjectConfig.getString("Editor.FocusedFileNotTool"));
	}

	/*!
		\since YSS 0.18.0

		return 项目中最后一个获得焦点的非工具文件的文件名（不带路径）。
		对于虚拟文件路径，返回虚拟文件路径的名称部分。对于真实文件路径，返回真实文件的文件名。
	*/
	QString YSSProject::getFocusedFileNameNotTool() {
		return getFocusedFileNotTool().getFileName();
	}

	/*!
		\since YSS 0.13.0
		从项目中移除所有编辑器打开的文件路径。
		这个API和YSSCore::Editor::FileServerManager中的编辑器打开文件列表是分离的。
		它只是单纯地修改项目文件中的数据，告诉项目没有文件被打开了，但它并不会真的使编辑器关闭所有文件。
	*/
	void YSSProject::removeAllEditorOpenedFiles() {
		d->ProjectConfig.remove("Editor.OpenedFiles");
		d->ProjectConfig.remove("Editor.OpenedFilesExtra");
	}

	/*!
		\since YSS 0.17.0
		\a areaID 编辑器打开文件所在的区域ID，默认为空字符串。

		从项目中移除指定区域的所有编辑器打开的文件路径。
	*/
	void YSSProject::removeEditorOpenedFilesInArea(const QString& areaID) {
		if (areaID.isEmpty() || areaID == "0") {
			d->ProjectConfig.remove("Editor.OpenedFiles");
		}
		else {
			d->ProjectConfig.remove("Editor.OpenedFilesExtra.s_" + areaID);
		}
	}

	/*!
		\since YSS 0.13.0
		return 当前项目的实例指针。
	*/
	YSSProject* YSSProject::getCurrentProject() {
		return YSSProjectPrivate::CurrentProject;
	}

	/*!
		\since YSS 0.13.0
		设置当前项目实例为 \a project 。
	*/
	void YSSProject::setCurrentProject(YSSProject* project) {
		if (YSSProjectPrivate::CurrentProject != nullptr) {
			delete YSSProjectPrivate::CurrentProject;
		}
		YSSProjectPrivate::CurrentProject = project;
	}

	// ============================================================
	//  备份功能
	// ============================================================

	/*!
		\since YSS 0.16.0
		为项目内相对路径 \a inProjRelativePth 指向的文件创建一份备份。
		文件内容从磁盘按原路径读取，存入备份虚拟存储中。
	*/
	void YSSProject::createFileBackup(const QString& inProjRelativePth) {
		Visindigo::Utility::VirtualStorage* storage = d->getBackupStorage();
		if (storage == nullptr) {
			return;
		}
		QString absPath = getProjectFolder().resolve(inProjRelativePth).getLocalPath();
		if (absPath.isEmpty()) {
			yErrorF << "Project file backup only supports local projects, current path: "
				<< getProjectPath().toString();
			return;
		}
		if (!Visindigo::Utility::FileUtility::isFileExist(absPath)) {
			yErrorF << "File not found for backup:" << absPath;
			return;
		}

		QByteArray content;
		{
			QFile file(absPath);
			if (!file.open(QIODevice::ReadOnly)) {
				// 读不到内容时不要写一份空备份：它会在数量达到上限时把旧的有效备份
				// 挤掉，用户以为有备份可回滚，实际拿到的是一份空文件。
				yErrorF << "Failed to open file for backup:" << absPath;
				return;
			}
			content = file.readAll();
			if (file.error() != QFileDevice::NoError) {
				yErrorF << "Failed to read file for backup:" << absPath;
				return;
			}
		}
		QDateTime now = QDateTime::currentDateTime();
		QString ext = d->fileExtension(inProjRelativePth);
		QString vpth = d->backupVirtualPath(inProjRelativePth, now, ext);

		storage->saveFile(vpth, content);

		// 清理超出上限的旧备份
		QString folder = d->escapeDots(inProjRelativePth);
		Visindigo::Utility::JsonConfig listing = storage->listFolder(folder, false);
		Visindigo::Utility::JsonConfig filesObj = listing.getObject("files");
		QStringList fileNames = filesObj.keys();
		if (fileNames.size() > d->BackupMaxCount) {
			// 按时间戳排序，保留最新的 BackupMaxCount 个
			QList<QPair<QDateTime, QString>> sorted;
			for (const QString& name : fileNames) {
				QDateTime ts = d->parseTimestampFromName(name);
				if (ts.isValid()) {
					sorted.append({ts, name});
				}
			}
			std::sort(sorted.begin(), sorted.end(),
				[](const QPair<QDateTime, QString>& a,
				   const QPair<QDateTime, QString>& b) {
					return a.first > b.first; // 降序，最新的在前
				});
			for (int i = d->BackupMaxCount; i < sorted.size(); ++i) {
				storage->removeFile(folder + "/" + sorted[i].second);
			}
		}
	}

	/*!
		\since YSS 0.16.0
		返回 \a inProjRelativePth 的所有备份时间列表。
	*/
	QList<QDateTime> YSSProject::getFileBackupList(const QString& inProjRelativePth) {
		QList<QDateTime> result;
		Visindigo::Utility::VirtualStorage* storage = d->getBackupStorage();
		if (storage == nullptr) {
			return result;
		}
		QString folder = d->escapeDots(inProjRelativePth);
		Visindigo::Utility::JsonConfig listing = storage->listFolder(folder, false);
		Visindigo::Utility::JsonConfig filesObj = listing.getObject("files");
		QStringList fileNames = filesObj.keys();

		for (const QString& name : fileNames) {
			QDateTime ts = d->parseTimestampFromName(name);
			if (ts.isValid()) {
				result.append(ts);
			}
		}
		std::sort(result.begin(), result.end(),
		          std::greater<QDateTime>());
		return result;
	}

	/*!
		\since YSS 0.16.0
		获取 \a inProjRelativePth 在 \a backupTime 时的备份内容。
	*/
	QByteArray YSSProject::getFileBackupContent(const QString& inProjRelativePth,
	                                             const QDateTime& backupTime) {
		Visindigo::Utility::VirtualStorage* storage = d->getBackupStorage();
		if (storage == nullptr) {
			return QByteArray();
		}
		QString ext = d->fileExtension(inProjRelativePth);
		QString vpth = d->backupVirtualPath(inProjRelativePth, backupTime, ext);
		return storage->readFile(vpth);
	}

	/*!
		\since YSS 0.16.0
		将 \a inProjRelativePth 在 \a backupTime 的备份还原到磁盘。
		若 \a restoreToPath 非空，则还原到指定路径；
		若 \a overwrite 为 false 且目标已存在，则不覆盖返回 false。

		return 还原成功返回 true；目标已存在且不覆盖时返回 false。
	*/
	bool YSSProject::restoreFileBackup(const QString& inProjRelativePth,
	                                    const QDateTime& backupTime,
	                                    const QString& restoreToPath, bool overwrite) {
		Visindigo::Utility::VirtualStorage* storage = d->getBackupStorage();
		if (storage == nullptr) {
			return false;
		}
		QString ext = d->fileExtension(inProjRelativePth);
		QString vpth = d->backupVirtualPath(inProjRelativePth, backupTime, ext);
		// 用 VID 判断备份是否存在，而不是判断内容是否为空：空文件的备份内容本来
		// 就是空的，按内容判断会把它当成"没有这份备份"，导致空文件永远无法还原。
		if (storage->getFileVID(vpth).isEmpty()) {
			return false;
		}
		QByteArray content = storage->readFile(vpth);

		QString targetPath = restoreToPath.isEmpty()
			? getProjectFolder().resolve(inProjRelativePth).getLocalPath()
			: restoreToPath;
		if (targetPath.isEmpty()) {
			yErrorF << "Project file backup only supports local projects, current path: "
				<< getProjectPath().toString();
			return false;
		}

		if (!overwrite && Visindigo::Utility::FileUtility::isFileExist(targetPath)) {
			return false;
		}

		Visindigo::Utility::FileOperation::ErrorCode saveResult = Visindigo::Utility::FileOperation::saveBinary(targetPath, content);
		if (saveResult != Visindigo::Utility::FileOperation::Success) {
			yErrorF << "Failed to restore file from backup: " << targetPath
				<< ", error: " << Visindigo::Utility::FileOperation::errorCodeName(saveResult);
			return false;
		}
		return true;
	}

	/*!
		\since YSS 0.16.0
		删除 \a inProjRelativePth 在 \a backupTime 的单份备份。
	*/
	void YSSProject::removeFileBackup(const QString& inProjRelativePth,
	                                   const QDateTime& backupTime) {
		Visindigo::Utility::VirtualStorage* storage = d->getBackupStorage();
		if (storage == nullptr) {
			return;
		}
		QString ext = d->fileExtension(inProjRelativePth);
		QString vpth = d->backupVirtualPath(inProjRelativePth, backupTime, ext);
		storage->removeFile(vpth);
	}

	/*!
		\since YSS 0.16.0
		删除 \a inProjRelativePth 的所有备份。
	*/
	void YSSProject::removeFileBackup(const QString& inProjRelativePth) {
		Visindigo::Utility::VirtualStorage* storage = d->getBackupStorage();
		if (storage == nullptr) {
			return;
		}
		QString folder = d->escapeDots(inProjRelativePth);
		Visindigo::Utility::JsonConfig listing = storage->listFolder(folder, false);
		Visindigo::Utility::JsonConfig filesObj = listing.getObject("files");
		QStringList fileNames = filesObj.keys();
		for (const QString& name : fileNames) {
			storage->removeFile(folder + "/" + name);
		}
	}

	/*!
		\since YSS 0.16.0
		删除项目中所有文件的全部备份。
		直接销毁数据库文件并重建空库，避免逐条 SQL DELETE 的开销。
	*/
	void YSSProject::removeAllFileBackup() {
		d->resetStorage(d->BackupStorage, "backup.db");
	}

	/*!
		\since YSS 0.16.0
		return 所有已备份文件的原始项目内相对路径列表。
	*/
	QStringList YSSProject::getAllFileBackups() {
		QStringList result;
		Visindigo::Utility::VirtualStorage* storage = d->getBackupStorage();
		if (storage == nullptr) {
			return result;
		}
		Visindigo::Utility::JsonConfig root = storage->listFolder("", false);
		Visindigo::Utility::JsonConfig foldersObj = root.getObject("sub_folders");
		QStringList escapedNames = foldersObj.keys();
		for (const QString& escaped : escapedNames) {
			QString origPath = escaped;
			origPath.replace(QLatin1Char('|'), QLatin1Char('.'));
			result.append(origPath);
		}
		return result;
	}

	/*!
		\since YSS 0.16.0
		设置每个文件保留的最大备份数量。超过上限时，最旧的备份会被自动清理。

		\a count 保留的最大备份数量。
	*/
	void YSSProject::setFileBackupMaxCount(qint32 count) {
		d->BackupMaxCount = (count > 0) ? count : 1;
	}

	/*!
		\since YSS 0.16.0

		return 当前设置的每文件最大备份数量。
	*/
	qint32 YSSProject::getFileBackupMaxCount() {
		return d->BackupMaxCount;
	}

	/*!
		\since YSS 0.17.0

		添加一个项目所需的插件ID到项目配置中。如果插件ID已存在，则不会重复添加。

		\a pluginID 插件 ID。
	*/
	void YSSProject::addRequiredPlugin(const QString& pluginID) {
		QStringList requiredPlugins = d->ProjectConfig.getStringList("Project.RequiredPlugins");
		if (not requiredPlugins.contains(pluginID)) {
			requiredPlugins.append(pluginID);
			d->ProjectConfig.setStringList("Project.RequiredPlugins", requiredPlugins);
		}
	}

	/*!
		\since YSS 0.17.0
		移除一个项目所需的插件ID从项目配置中。如果插件ID不存在，则不会有任何操作。

		\a pluginID 插件 ID。
	*/
	void YSSProject::removeRequiredPlugin(const QString& pluginID) {
		QStringList requiredPlugins = d->ProjectConfig.getStringList("Project.RequiredPlugins");
		if (requiredPlugins.contains(pluginID)) {
			requiredPlugins.removeAll(pluginID);
			d->ProjectConfig.setStringList("Project.RequiredPlugins", requiredPlugins);
		}
	}
	
	/*!
		\since YSS 0.17.0
		设置项目所需的插件ID列表到项目配置中。这个函数会覆盖原有的列表。

		\a pluginIDs 插件 ID 列表。
	*/
	void YSSProject::setRequiredPlugins(const QStringList& pluginIDs) {
		d->ProjectConfig.setStringList("Project.RequiredPlugins", pluginIDs);
	}

	/*!
		\since YSS 0.17.0
		return 当前项目所需的插件ID列表。
	*/
	QStringList YSSProject::getRequiredPlugins() {
		return d->ProjectConfig.getStringList("Project.RequiredPlugins");
	}

	/*!
		\since YSS 0.17.0
		升级项目。这个函数会将项目配置文件升级到最新版本，并在必要时进行数据迁移。
		它会根据当前项目的版本号，逐步应用升级步骤，直到达到最新版本。

		return 是否成功升级。

		请注意，在部分极端情况下，升级可能中途失败，此时项目可能处于不完整状态。建议在升级前备份项目文件。
		
	*/
	bool YSSProject::updateProject() {
		bool rtn = true;
		if (getProjectVersion() == Visindigo::General::Version("0.1")) {
			d->ProjectConfig.setString("Project.Version", "0.2");
			// nothing special to do for 0.2
		}
		return rtn;
	}

	/*!
		\since YSS 0.17.0
		为指定文件记录偏好的文件服务 ID。

		\a uri 文件身份。
		\a serverID 文件服务 ID。
	*/
	void YSSProject::setFilePreferredFileServer(const YSSURI& uri, const QString& serverID) {
		if (not uri.isValid()) {
			yErrorF << "Invalid URI, cannot set preferred file server";
			return;
		}
		const QString storedPath = d->uriToStr(uri);
		QList<QPair<QString, QString>> entries = d->preferredFileServerEntries();
		for (int i = 0; i < entries.size(); ++i) {
			if (d->strToUri(entries.at(i).first) == uri) {
				entries[i].second = serverID;
				d->writePreferredFileServerEntries(entries);
				return;
			}
		}
		entries.append({ storedPath, serverID });
		d->writePreferredFileServerEntries(entries);
	}

	/*!
		\since YSS 0.17.0
		\a uri 指定的文件。
		return 指定文件的偏好文件服务ID，如果没有设置，则返回空字符串。
	*/
	QString YSSProject::getFilePreferredFileServer(const YSSURI& uri) {
		if (not uri.isValid()) {
			return QString();
		}
		const QList<QPair<QString, QString>> entries = d->preferredFileServerEntries();
		for (const auto& entry : entries) {
			if (d->strToUri(entry.first) == uri) {
				return entry.second;
			}
		}
		return QString();
	}

	/*!
		\since YSS 0.17.0
		\a uri 指定的文件。

		删除指定文件的偏好文件服务设置。如果指定文件没有偏好文件服务，则不会有任何操作。

		偏好只在这一处被删除：关闭编辑器不会清掉它，项目里记录的是"这个文件习惯用什么打开"，
		与当前是否打开无关。
	*/
	void YSSProject::removeFilePreferredFileServer(const YSSURI& uri) {
		if (not uri.isValid()) {
			return;
		}
		QList<QPair<QString, QString>> entries = d->preferredFileServerEntries();
		for (int i = 0; i < entries.size(); ++i) {
			if (d->strToUri(entries.at(i).first) == uri) {
				entries.removeAt(i);
				d->writePreferredFileServerEntries(entries);
				return;
			}
		}
	}

	/*!
		\since YSS 0.17.0
		\a uri 指定的文件。
		return 如果指定文件有偏好文件服务，则返回true，否则返回false。
	*/
	bool YSSProject::isFileHasPreferredFileServer(const YSSURI& uri) {
		if (not uri.isValid()) {
			return false;
		}
		const QList<QPair<QString, QString>> entries = d->preferredFileServerEntries();
		for (const auto& entry : entries) {
			if (d->strToUri(entry.first) == uri) {
				return true;
			}
		}
		return false;
	}

}