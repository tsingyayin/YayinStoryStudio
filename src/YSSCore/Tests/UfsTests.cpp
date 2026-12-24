#include <QtCore/qcoreapplication.h>
#include <QtCore/qdebug.h>
#include <QtCore/qdir.h>
#include <QtCore/qelapsedtimer.h>
#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qlist.h>
#include <QtCore/qmetatype.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qtemporarydir.h>
#include <QtCore/qthread.h>
#include <cstdio>
#include <functional>
#include <tuple>
#include "General/YSSUnifiedFileSystem.h"

using namespace YSSCore::General;
using UFS = YSSUnifiedFileSystem;

namespace {
	int gPassed = 0;
	int gFailed = 0;
	QString gCurrent;
	QString gTempRoot;

	void logLine(const QString& message) {
		const QByteArray bytes = message.toLocal8Bit();
		std::fprintf(stdout, "%s\n", bytes.constData());
		std::fflush(stdout);
	}

	void check(bool condition, const QString& message) {
		if (condition) {
			++gPassed;
			return;
		}
		++gFailed;
		logLine(QStringLiteral("  FAIL [") + gCurrent + QStringLiteral("] ") + message);
	}

	bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 5000) {
		QElapsedTimer timer;
		timer.start();
		while (!predicate()) {
			if (timer.elapsed() > timeoutMs) {
				return predicate();
			}
			QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
			QThread::msleep(1);
		}
		return true;
	}

	void pumpFor(int ms) {
		QElapsedTimer timer;
		timer.start();
		while (timer.elapsed() < ms) {
			QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
			QThread::msleep(1);
		}
	}

	QString localPath(const QString& relative) {
		return QDir::cleanPath(gTempRoot + QLatin1Char('/') + relative);
	}

	YSSURI uriOf(const QString& relative) {
		return YSSURI::fromLocalPath(localPath(relative));
	}

	bool ensureDir(const QString& relative) {
		return QDir().mkpath(localPath(relative));
	}

	void writeLocalFile(const QString& path, const QByteArray& data) {
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			check(false, QStringLiteral("cannot open local file for writing: ") + path);
			return;
		}
		file.write(data);
		file.close();
	}

	QByteArray readLocalFile(const QString& path) {
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly)) {
			return QByteArray();
		}
		return file.readAll();
	}

	bool localExists(const QString& path) {
		const QFileInfo info(path);
		return info.exists() || info.isSymLink();
	}

	bool waitTasksEmpty(UFS* fs, const QString& label, int timeoutMs = 3000) {
		const bool empty = waitUntil([fs]() { return fs->getTasks().isEmpty(); }, timeoutMs);
		check(empty, label + QStringLiteral(": tasks not drained"));
		return empty;
	}

	class ScopedReply {
	public:
		explicit ScopedReply(YSSFileSystemReply* reply) : Reply(reply) {
			if (this->Reply != nullptr) {
				this->Reply->setAutoDelete(false);
			}
		}
		~ScopedReply() {
			delete this->Reply;
		}
		ScopedReply(const ScopedReply&) = delete;
		ScopedReply& operator=(const ScopedReply&) = delete;
		YSSFileSystemReply* operator->() const {
			return this->Reply;
		}
		YSSFileSystemReply* get() const {
			return this->Reply;
		}
		bool wait(const QString& label, int timeoutMs = 5000) {
			if (this->Reply == nullptr) {
				check(false, label + QStringLiteral(": reply is null"));
				return false;
			}
			if (!waitUntil([this]() { return this->Reply->isFinished(); }, timeoutMs)) {
				check(false, label + QStringLiteral(": timed out"));
				return false;
			}
			return true;
		}
		bool ok(const QString& label, int timeoutMs = 5000) {
			if (!this->wait(label, timeoutMs)) {
				return false;
			}
			const bool good = !this->Reply->getError().isError();
			check(good, label + QStringLiteral(": unexpected error ") + this->Reply->getError().toString());
			return good;
		}
		bool fails(YSSFileError::ErrorType type, const QString& label, int timeoutMs = 5000) {
			if (!this->wait(label, timeoutMs)) {
				return false;
			}
			const bool good = this->Reply->getError().getType() == type;
			check(good, label + QStringLiteral(": expected error type %1, got %2")
				.arg(static_cast<int>(type)).arg(this->Reply->getError().toString()));
			return good;
		}
		YSSFileSystemReply* Reply = nullptr;
	};

	void testLocalBasicOperations(UFS* fs) {
		check(ensureDir("basic"), QStringLiteral("create basic dir"));
		const YSSURI base = uriOf("basic");
		const YSSURI fileA = base.resolve("a.txt");
		const QByteArray hello("hello", 5);
		{
			ScopedReply reply(fs->write(fileA, hello));
			check(reply.get() != nullptr, QStringLiteral("write returns a reply"));
			check(reply.get() != nullptr && !reply->isFinished(), QStringLiteral("write completes asynchronously"));
			check(reply.ok("write a.txt"), QStringLiteral("write a.txt ok"));
			check(reply.get() != nullptr && reply->getOperation() == UFS::Operation::Write,
				QStringLiteral("reply operation is Write"));
			check(reply.get() != nullptr && reply->getUri() == fileA, QStringLiteral("reply uri matches"));
		}
		check(readLocalFile(localPath("basic/a.txt")) == hello, QStringLiteral("file content after write"));
		{
			ScopedReply reply(fs->read(fileA));
			check(reply.ok("read a.txt"), QStringLiteral("read a.txt ok"));
			check(reply.get() != nullptr && reply->getData() == hello, QStringLiteral("read data matches"));
			check(reply.get() != nullptr && reply->getBytesTransferred() == hello.size(),
				QStringLiteral("read bytes reported"));
		}
		{
			ScopedReply reply(fs->stat(fileA));
			check(reply.ok("stat a.txt"), QStringLiteral("stat a.txt ok"));
			const YSSFileAttributes attributes = reply.get() != nullptr ? reply->getAttributes() : YSSFileAttributes();
			check(attributes.hasField(YSSFileAttributes::Field::IsDirectory) && !attributes.isDirectory(),
				QStringLiteral("stat reports regular file"));
			check(attributes.getSize() == static_cast<quint64>(hello.size()), QStringLiteral("stat reports size"));
		}
		{
			ScopedReply reply(fs->list(base));
			check(reply.ok("list base"), QStringLiteral("list base ok"));
			const QList<YSSFileEntry> entries = reply.get() != nullptr ? reply->getEntries() : QList<YSSFileEntry>();
			bool found = false;
			for (const YSSFileEntry& entry : entries) {
				if (entry.getName() == QLatin1String("a.txt")) {
					found = true;
					check(entry.getUri() == fileA, QStringLiteral("listed entry uri matches"));
				}
			}
			check(found, QStringLiteral("list contains a.txt"));
		}
		const YSSURI fileB = base.resolve("b.txt");
		{
			ScopedReply reply(fs->rename(fileA, fileB));
			check(reply.ok("rename a to b"), QStringLiteral("rename a.txt ok"));
		}
		check(!localExists(localPath("basic/a.txt")), QStringLiteral("rename removed source"));
		check(readLocalFile(localPath("basic/b.txt")) == hello, QStringLiteral("rename preserved content"));
		const YSSURI subDir = base.resolve("sub");
		{
			ScopedReply reply(fs->mkdir(subDir));
			check(reply.ok("mkdir sub"), QStringLiteral("mkdir ok"));
		}
		check(QDir(localPath("basic/sub")).exists(), QStringLiteral("mkdir created directory"));
		{
			ScopedReply reply(fs->rmdir(subDir));
			check(reply.ok("rmdir sub"), QStringLiteral("rmdir ok"));
		}
		check(!QDir(localPath("basic/sub")).exists(), QStringLiteral("rmdir removed directory"));
		const YSSURI fileC = base.resolve("c.txt");
		const YSSURI fileD = base.resolve("d.txt");
		{
			ScopedReply reply(fs->copy(fileB, fileC));
			check(reply.ok("copy b to c"), QStringLiteral("copy file ok"));
		}
		check(readLocalFile(localPath("basic/c.txt")) == hello, QStringLiteral("copy preserved content"));
		{
			ScopedReply reply(fs->move(fileC, fileD));
			check(reply.ok("move c to d"), QStringLiteral("move file ok"));
		}
		check(!localExists(localPath("basic/c.txt")), QStringLiteral("move removed source"));
		check(readLocalFile(localPath("basic/d.txt")) == hello, QStringLiteral("move preserved content"));
		{
			ScopedReply reply(fs->remove(fileD));
			check(reply.ok("remove d"), QStringLiteral("remove file ok"));
		}
		check(!localExists(localPath("basic/d.txt")), QStringLiteral("remove deleted file"));
		waitTasksEmpty(fs, QStringLiteral("basic"));
	}

	void testSyncAndStats(UFS* fs) {
		check(ensureDir("sync"), QStringLiteral("create sync dir"));
		const YSSURI file = uriOf("sync/data.bin");
		const QByteArray payload("sync-payload-123", 16);
		const std::tuple<qint64, qint64> before = fs->getTransferredBytes();
		YSSFileError error;
		check(fs->writeSync(file, payload, &error), QStringLiteral("writeSync ok: ") + error.toString());
		check(readLocalFile(localPath("sync/data.bin")) == payload, QStringLiteral("writeSync wrote content"));
		QByteArray readBack;
		error = YSSFileError();
		check(fs->readSync(file, &readBack, &error), QStringLiteral("readSync ok: ") + error.toString());
		check(readBack == payload, QStringLiteral("readSync content matches"));
		const std::tuple<qint64, qint64> after = fs->getTransferredBytes();
		check(std::get<1>(after) - std::get<1>(before) >= payload.size(), QStringLiteral("write stats accumulated"));
		check(std::get<0>(after) - std::get<0>(before) >= payload.size(), QStringLiteral("read stats accumulated"));
		bool localFound = false;
		const QList<std::tuple<QString, qint64, qint64>> stats = fs->getTransferredBytesByProvider();
		for (const auto& item : stats) {
			if (std::get<0>(item) == QLatin1String("local")) {
				localFound = true;
				check(std::get<1>(item) >= 0 && std::get<2>(item) >= 0, QStringLiteral("local stats non-negative"));
			}
		}
		check(localFound, QStringLiteral("provider stats contain local"));
		check(!fs->readSync(file, nullptr, &error), QStringLiteral("readSync rejects null output"));
		error = YSSFileError();
		check(fs->removeSync(file, &error), QStringLiteral("removeSync ok: ") + error.toString());
		check(!localExists(localPath("sync/data.bin")), QStringLiteral("removeSync removed file"));

		const YSSURI trash = uriOf("sync/trash.txt");
		error = YSSFileError();
		check(fs->writeSync(trash, QByteArray("trash", 5), &error), QStringLiteral("prepare recycle file"));
		const bool canRecycle = fs->getCapabilities(trash).testFlag(UFS::CanRecycle);
		YSSFileError recycleError;
		const bool recycled = fs->recycleSync(trash, &recycleError);
		if (canRecycle) {
			check(recycled, QStringLiteral("recycleSync ok: ") + recycleError.toString());
			check(!localExists(localPath("sync/trash.txt")), QStringLiteral("recycle removed file"));
		}
		else {
			check(!recycled, QStringLiteral("recycleSync fails without CanRecycle"));
			check(recycleError.getType() == YSSFileError::ErrorType::NotSupported,
				QStringLiteral("recycleSync error is NotSupported"));
			YSSFileError cleanupError;
			fs->removeSync(trash, &cleanupError);
		}
		waitTasksEmpty(fs, QStringLiteral("sync"));
	}

	void testSerializationAndLifecycle(UFS* fs) {
		check(ensureDir("serial"), QStringLiteral("create serial dir"));
		const YSSURI file = uriOf("serial/order.txt");
		QList<quint64> queuedIds;
		QList<quint64> startedIds;
		QList<quint64> finishedIds;
		QList<quint64> progressedIds;
		QList<quint64> finishOrder;
		bool allFinishedOk = true;
		const QMetaObject::Connection queuedConn = QObject::connect(fs, &UFS::taskQueued, fs,
			[&](const YSSFileSystemTask& task) { queuedIds.append(task.getId()); });
		const QMetaObject::Connection startedConn = QObject::connect(fs, &UFS::taskStarted, fs,
			[&](const YSSFileSystemTask& task) { startedIds.append(task.getId()); });
		const QMetaObject::Connection finishedConn = QObject::connect(fs, &UFS::taskFinished, fs,
			[&](quint64 id, bool ok) {
				finishedIds.append(id);
				if (!ok) {
					allFinishedOk = false;
				}
			});
		const QMetaObject::Connection progressConn = QObject::connect(fs, &UFS::taskProgressed, fs,
			[&](quint64 id, qint64, qint64) { progressedIds.append(id); });
		{
			ScopedReply first(fs->write(file, QByteArray("first", 5)));
			ScopedReply second(fs->write(file, QByteArray("second", 6)));
			check(first.get() != nullptr && second.get() != nullptr, QStringLiteral("both writes return replies"));
			check(first.get() != nullptr && second.get() != nullptr && first->getId() < second->getId(),
				QStringLiteral("task ids ascend"));
			check(first.get() != nullptr && second.get() != nullptr && !first->isFinished() && !second->isFinished(),
				QStringLiteral("queued writes not finished synchronously"));
			const quint64 firstId = first.get() != nullptr ? first->getId() : 0;
			const quint64 secondId = second.get() != nullptr ? second->getId() : 0;
			const QMetaObject::Connection orderConn1 = QObject::connect(first.get(), &YSSFileSystemReply::finished, fs,
				[&, firstId]() { finishOrder.append(firstId); });
			const QMetaObject::Connection orderConn2 = QObject::connect(second.get(), &YSSFileSystemReply::finished, fs,
				[&, secondId]() { finishOrder.append(secondId); });
			check(fs->getQueuedTaskCount() >= 2, QStringLiteral("both same-uri writes queued"));
			check(first.ok("first same-uri write"), QStringLiteral("first write ok"));
			check(second.ok("second same-uri write"), QStringLiteral("second write ok"));
			QObject::disconnect(orderConn1);
			QObject::disconnect(orderConn2);
			check(finishOrder.size() == 2 && finishOrder.at(0) < finishOrder.at(1),
				QStringLiteral("same-uri requests finish in FIFO order"));
			check(readLocalFile(localPath("serial/order.txt")) == QByteArray("second", 6),
				QStringLiteral("last queued write wins"));
			check(queuedIds.contains(firstId) && queuedIds.contains(secondId),
				QStringLiteral("taskQueued emitted for both"));
			check(startedIds.contains(firstId) && startedIds.contains(secondId),
				QStringLiteral("taskStarted emitted for both"));
			check(finishedIds.contains(firstId) && finishedIds.contains(secondId) && allFinishedOk,
				QStringLiteral("taskFinished(true) emitted for both"));
		}
		const QByteArray big(600 * 1024, 'x');
		const YSSURI bigFile = uriOf("serial/big.bin");
		quint64 bigId = 0;
		{
			ScopedReply reply(fs->write(bigFile, big));
			check(reply.get() != nullptr, QStringLiteral("big write reply"));
			bigId = reply.get() != nullptr ? reply->getId() : 0;
			check(reply.ok("big write", 10000), QStringLiteral("big write ok"));
		}
		check(progressedIds.contains(bigId), QStringLiteral("taskProgressed emitted for big write"));
		check(finishedIds.contains(bigId), QStringLiteral("taskFinished emitted for big write"));
		QObject::disconnect(queuedConn);
		QObject::disconnect(startedConn);
		QObject::disconnect(finishedConn);
		QObject::disconnect(progressConn);
		waitTasksEmpty(fs, QStringLiteral("serial"));
	}

	void testCopyMoveEdgeCases(UFS* fs) {
		check(ensureDir("copy/src/sub"), QStringLiteral("create copy source tree"));
		writeLocalFile(localPath("copy/src/a.txt"), "A");
		const QByteArray binary("\x00\x01\xff", 3);
		writeLocalFile(localPath("copy/src/sub/b.bin"), binary);
		const YSSURI src = uriOf("copy/src");
		const YSSURI dst = uriOf("copy/dst");
		{
			ScopedReply reply(fs->copy(src, dst));
			check(reply.ok("copy tree"), QStringLiteral("copy tree ok"));
		}
		check(readLocalFile(localPath("copy/dst/a.txt")) == QByteArray("A", 1), QStringLiteral("copied file content"));
		check(readLocalFile(localPath("copy/dst/sub/b.bin")) == binary, QStringLiteral("copied binary content"));
		writeLocalFile(localPath("copy/dst/a.txt"), "MARKER");
		{
			ScopedReply reply(fs->copy(uriOf("copy/src/a.txt"), dst.resolve("a.txt")));
			check(reply.fails(YSSFileError::ErrorType::AlreadyExists, "copy to existing target"),
				QStringLiteral("copy existing target rejected"));
		}
		check(readLocalFile(localPath("copy/dst/a.txt")) == QByteArray("MARKER", 6),
			QStringLiteral("existing target untouched"));
		const YSSURI existingTarget = uriOf("copy/existing.txt");
		writeLocalFile(localPath("copy/existing.txt"), "KEEP");
		{
			ScopedReply reply(fs->copy(uriOf("copy/src/a.txt"), existingTarget));
			check(reply.fails(YSSFileError::ErrorType::AlreadyExists, "copy file to existing file"),
				QStringLiteral("copy onto existing file rejected"));
		}
		check(readLocalFile(localPath("copy/existing.txt")) == QByteArray("KEEP", 4),
			QStringLiteral("existing file preserved"));
		{
			ScopedReply reply(fs->copy(src, src.resolve("sub/inside")));
			check(reply.fails(YSSFileError::ErrorType::InvalidConfiguration, "copy dir into itself"),
				QStringLiteral("copy into self rejected"));
		}
		check(!QDir(localPath("copy/src/sub/inside")).exists(), QStringLiteral("copy into self created nothing"));
		const YSSURI fileSrc = uriOf("copy/src/a.txt");
		const YSSURI moved = uriOf("copy/moved.txt");
		{
			ScopedReply reply(fs->move(fileSrc, moved));
			check(reply.ok("move file"), QStringLiteral("move file ok"));
		}
		check(!localExists(localPath("copy/src/a.txt")), QStringLiteral("move removed source"));
		check(readLocalFile(localPath("copy/moved.txt")) == QByteArray("A", 1), QStringLiteral("move preserved content"));
		const YSSURI occupied = uriOf("copy/occupied.txt");
		writeLocalFile(localPath("copy/occupied.txt"), "OCCUPIED");
		{
			ScopedReply reply(fs->move(moved, occupied));
			check(reply.fails(YSSFileError::ErrorType::AlreadyExists, "move to existing"),
				QStringLiteral("move onto existing rejected"));
		}
		check(localExists(localPath("copy/moved.txt")) && localExists(localPath("copy/occupied.txt")),
			QStringLiteral("move conflict preserves both sides"));
		check(readLocalFile(localPath("copy/occupied.txt")) == QByteArray("OCCUPIED", 8),
			QStringLiteral("move conflict preserves target"));
		{
			ScopedReply reply(fs->remove(dst));
			check(reply.ok("remove tree"), QStringLiteral("remove tree ok"));
		}
		check(!QDir(localPath("copy/dst")).exists(), QStringLiteral("remove tree deleted directory"));
		{
			ScopedReply reply(fs->copy(uriOf("copy/missing.txt"), uriOf("copy/missing-copy.txt")));
			check(reply.fails(YSSFileError::ErrorType::NotFound, "copy missing source"),
				QStringLiteral("copy missing source rejected"));
		}
		{
			ScopedReply reply(fs->remove(uriOf("copy/missing.txt")));
			check(reply.fails(YSSFileError::ErrorType::NotFound, "remove missing"),
				QStringLiteral("remove missing rejected"));
		}
		waitTasksEmpty(fs, QStringLiteral("copy"));
	}

	void testCancelQueuedReplies(UFS* fs) {
		check(ensureDir("cancel"), QStringLiteral("create cancel dir"));
		const YSSURI file = uriOf("cancel/file.txt");
		{
			ScopedReply first(fs->write(file, QByteArray("one", 3)));
			ScopedReply second(fs->write(file, QByteArray("two", 3)));
			check(first.get() != nullptr && second.get() != nullptr, QStringLiteral("cancel setup replies"));
			delete second.Reply;
			second.Reply = nullptr;
			check(fs->getTasks().size() == 1, QStringLiteral("destroying queued reply removes its task"));
			check(first.ok("write after canceling follower"), QStringLiteral("surviving write ok"));
			check(readLocalFile(localPath("cancel/file.txt")) == QByteArray("one", 3),
				QStringLiteral("surviving write content"));
		}
		{
			ScopedReply first(fs->write(file, QByteArray("three", 5)));
			ScopedReply second(fs->write(file, QByteArray("four", 4)));
			check(first.get() != nullptr && second.get() != nullptr, QStringLiteral("cancel setup replies 2"));
			delete first.Reply;
			first.Reply = nullptr;
			check(second.ok("write after canceling head"), QStringLiteral("follower runs after head canceled"));
			check(readLocalFile(localPath("cancel/file.txt")) == QByteArray("four", 4),
				QStringLiteral("follower content"));
		}
		waitTasksEmpty(fs, QStringLiteral("cancel"));
	}

	void testCrossBackendRelayFailure(UFS* fs) {
		check(ensureDir("relay"), QStringLiteral("create relay dir"));
		const YSSURI sshSource = YSSURI::fromSsh("ufsuser", "127.0.0.1", 22, "/tmp/ufs-relay-src.txt");
		check(sshSource.isRemote(), QStringLiteral("ssh source uri valid"));
		const YSSURI localTarget = uriOf("relay/from-ssh.txt");
		{
			ScopedReply reply(fs->copy(sshSource, localTarget));
			check(reply.fails(YSSFileError::ErrorType::NeedsCredentials, "ssh->local copy"),
				QStringLiteral("ssh->local copy fails without connection"));
		}
		check(!localExists(localPath("relay/from-ssh.txt")), QStringLiteral("failed relay created no target"));
		waitTasksEmpty(fs, QStringLiteral("relay"));
		{
			ScopedReply reply(fs->write(localTarget, QByteArray("after", 5)));
			check(reply.ok("write target after failed relay"), QStringLiteral("relay released target key"));
		}
		const YSSURI localSource = uriOf("relay/move-me.txt");
		writeLocalFile(localPath("relay/move-me.txt"), "move");
		const YSSURI sshTarget = YSSURI::fromSsh("ufsuser", "127.0.0.1", 22, "/tmp/ufs-relay-target.txt");
		{
			ScopedReply reply(fs->move(localSource, sshTarget));
			check(reply.fails(YSSFileError::ErrorType::NeedsCredentials, "local->ssh move"),
				QStringLiteral("local->ssh move fails without connection"));
		}
		check(readLocalFile(localPath("relay/move-me.txt")) == QByteArray("move", 4),
			QStringLiteral("failed local->ssh move preserves source"));
		const YSSURI localTarget2 = uriOf("relay/move-from-ssh.txt");
		{
			ScopedReply reply(fs->move(sshSource, localTarget2));
			check(reply.fails(YSSFileError::ErrorType::NeedsCredentials, "ssh->local move"),
				QStringLiteral("ssh->local move fails without connection"));
		}
		check(!localExists(localPath("relay/move-from-ssh.txt")), QStringLiteral("failed move created no target"));
		waitTasksEmpty(fs, QStringLiteral("relay 2"));
		{
			ScopedReply reply(fs->write(localSource, QByteArray("still", 5)));
			check(reply.ok("write source after failed move"), QStringLiteral("relay released source key"));
		}
	}

	void testWatchers(UFS* fs) {
		check(ensureDir("watch"), QStringLiteral("create watch dir"));
		const YSSURI file = uriOf("watch/file.txt");
		writeLocalFile(localPath("watch/file.txt"), "initial");
		QList<YSSURI> fileEvents;
		const QMetaObject::Connection fileConn = QObject::connect(fs, &UFS::fileChanged, fs,
			[&](const YSSURI& uri) { fileEvents.append(uri); });
		YSSFileError error;
		check(fs->watchFile(file, &error), QStringLiteral("watchFile: ") + error.toString());
		check(fs->watchFile(file, &error), QStringLiteral("watchFile second registration"));
		check(fs->getWatchedFiles().contains(file), QStringLiteral("getWatchedFiles contains file"));
		pumpFor(450);
		fileEvents.clear();
		writeLocalFile(localPath("watch/file.txt"), "external-1");
		check(waitUntil([&]() { return !fileEvents.isEmpty(); }, 4000),
			QStringLiteral("external file change delivered"));
		if (!fileEvents.isEmpty()) {
			check(fileEvents.first() == file, QStringLiteral("fileChanged uri matches"));
		}
		pumpFor(250);
		fileEvents.clear();
		{
			ScopedReply reply(fs->write(file, QByteArray("self-written", 12)));
			check(reply.ok("self write watched file"), QStringLiteral("self write ok"));
		}
		pumpFor(500);
		check(fileEvents.isEmpty(), QStringLiteral("self write suppressed from fileChanged"));
		writeLocalFile(localPath("watch/file.txt"), "external-after-self-longer");
		check(waitUntil([&]() { return !fileEvents.isEmpty(); }, 4000),
			QStringLiteral("external change after self write delivered"));
		pumpFor(250);
		fileEvents.clear();
		check(fs->unwatchFile(file), QStringLiteral("unwatch first reference"));
		writeLocalFile(localPath("watch/file.txt"), "external-2");
		check(waitUntil([&]() { return !fileEvents.isEmpty(); }, 4000),
			QStringLiteral("still watched with one reference"));
		pumpFor(250);
		check(fs->unwatchFile(file), QStringLiteral("unwatch second reference"));
		check(!fs->unwatchFile(file), QStringLiteral("unwatch third returns false"));
		pumpFor(350);
		fileEvents.clear();
		writeLocalFile(localPath("watch/file.txt"), "external-3");
		pumpFor(600);
		check(fileEvents.isEmpty(), QStringLiteral("no file events after unwatch"));
		QObject::disconnect(fileConn);

		check(ensureDir("watchdir"), QStringLiteral("create watchdir"));
		const YSSURI dir = uriOf("watchdir");
		QList<YSSURI> dirEvents;
		const QMetaObject::Connection dirConn = QObject::connect(fs, &UFS::directoryChanged, fs,
			[&](const YSSURI& uri) { dirEvents.append(uri); });
		check(fs->watchDirectory(dir, &error), QStringLiteral("watchDirectory: ") + error.toString());
		pumpFor(100);
		writeLocalFile(localPath("watchdir/new.txt"), "n");
		check(waitUntil([&]() { return !dirEvents.isEmpty(); }, 4000),
			QStringLiteral("directory change delivered"));
		if (!dirEvents.isEmpty()) {
			check(dirEvents.first() == dir, QStringLiteral("directoryChanged uri matches"));
		}
		check(fs->unwatchDirectory(dir), QStringLiteral("unwatchDirectory ok"));
		pumpFor(350);
		dirEvents.clear();
		writeLocalFile(localPath("watchdir/new2.txt"), "n2");
		pumpFor(600);
		check(dirEvents.isEmpty(), QStringLiteral("no directory events after unwatch"));
		QObject::disconnect(dirConn);
	}

	void testSshConnectionApi(UFS* fs) {
		Visindigo::Network::SshConnectConfig invalid;
		check(!fs->addSshConnection(invalid), QStringLiteral("invalid ssh config rejected"));
		QString lastAuthority;
		bool lastOk = true;
		QString lastMessage;
		const QMetaObject::Connection conn = QObject::connect(fs, &UFS::sshConnectFinished, fs,
			[&](const QString& authority, bool ok, const QString& message) {
				lastAuthority = authority;
				lastOk = ok;
				lastMessage = message;
			});
		const QString ghost = QStringLiteral("ghost@127.0.0.1:65001");
		fs->connectSsh(ghost);
		check(lastAuthority == ghost && !lastOk && !lastMessage.isEmpty(),
			QStringLiteral("connectSsh unknown emits failure"));
		QObject::disconnect(conn);
		check(fs->getSshAuthorities().isEmpty(), QStringLiteral("no configured authorities yet"));

		Visindigo::Network::SshConnectConfig config;
		config.Host = QStringLiteral("Example.COM");
		config.Port = 2222;
		config.User = QStringLiteral("alice");
		config.AuthMethod = Visindigo::Network::SshAuthMethod::Password;
		config.Password = QStringLiteral("secret");
		check(config.isValid(), QStringLiteral("test ssh config valid"));
		check(fs->addSshConnection(config), QStringLiteral("addSshConnection ok"));
		check(fs->isSshConfigured(QStringLiteral("alice@example.com:2222")),
			QStringLiteral("configured lookup folds host case"));
		check(!fs->isSshReady(QStringLiteral("alice@example.com:2222")),
			QStringLiteral("configured ssh not ready before connect"));
		const QStringList authorities = fs->getSshAuthorities();
		check(authorities.size() == 1 && authorities.first() == QLatin1String("alice@Example.COM:2222"),
			QStringLiteral("authority list preserves configured spelling"));
		check(fs->removeSshConnection(QStringLiteral("alice@example.com:2222")),
			QStringLiteral("removeSshConnection folds host case"));
		check(fs->getSshAuthorities().isEmpty(), QStringLiteral("ssh authority removed"));
		check(!fs->removeSshConnection(QStringLiteral("alice@example.com:2222")),
			QStringLiteral("removing unknown authority returns false"));

		const YSSURI sshUri = YSSURI::fromSsh("nobody", "example.net", 2222, "/srv/file.txt");
		const UFS::Capabilities sshCaps = fs->getCapabilities(sshUri);
		check(sshCaps.testFlag(UFS::CanRead) && sshCaps.testFlag(UFS::CanWrite)
			&& sshCaps.testFlag(UFS::PathCaseSensitive), QStringLiteral("ssh capabilities"));
		check(!sshCaps.testFlag(UFS::CanRecycle), QStringLiteral("ssh has no recycle capability"));
		check(!fs->isReady(sshUri), QStringLiteral("unconnected ssh is not ready"));
		YSSFileError watchError;
		check(!fs->watchFile(sshUri, &watchError), QStringLiteral("ssh file watch unsupported"));
		check(watchError.getType() == YSSFileError::ErrorType::NotSupported,
			QStringLiteral("ssh watch error is NotSupported"));
	}

	void testRemoveSshConnectionAbortsPending(UFS* fs) {
		Visindigo::Network::SshConnectConfig config;
		config.Host = QStringLiteral("pending.example.com");
		config.Port = 2222;
		config.User = QStringLiteral("bob");
		config.AuthMethod = Visindigo::Network::SshAuthMethod::Password;
		config.Password = QStringLiteral("secret");
		check(config.isValid(), QStringLiteral("pending ssh config valid"));
		check(fs->addSshConnection(config), QStringLiteral("add pending ssh connection"));
		const QString authority = QStringLiteral("bob@pending.example.com:2222");
		const YSSURI file = YSSURI::fromSsh(QStringLiteral("bob"), QStringLiteral("pending.example.com"),
			2222, QStringLiteral("/srv/data.txt"));
		ScopedReply reply(fs->read(file));
		check(reply.get() != nullptr && !reply->isFinished(), QStringLiteral("ssh request queued asynchronously"));
		check(fs->getTasks().size() == 1, QStringLiteral("queued ssh task present"));
		check(fs->removeSshConnection(authority), QStringLiteral("remove connection with queued task"));
		check(reply.get() != nullptr && reply->isFinished(), QStringLiteral("removal aborts queued reply synchronously"));
		check(reply.get() != nullptr && reply->getError().getType() == YSSFileError::ErrorType::Aborted,
			QStringLiteral("queued reply error is Aborted"));
		check(fs->getTasks().isEmpty(), QStringLiteral("aborted queued task removed"));
		check(fs->getSshAuthorities().isEmpty(), QStringLiteral("authority removed after abort"));
	}

	void testVirtualAndRejectedRequests(UFS* fs) {
		const YSSURI resource = YSSURI::fromString(QStringLiteral("qrc:/ysscore/nonexistent.txt"));
		{
			ScopedReply reply(fs->write(resource, QByteArray("x", 1)));
			check(reply.get() != nullptr, QStringLiteral("readonly write returns a reply"));
			check(reply.get() != nullptr && !reply->isFinished(),
				QStringLiteral("readonly write fails asynchronously"));
			check(reply.fails(YSSFileError::ErrorType::NotSupported, "write to qrc"),
				QStringLiteral("write to qrc rejected as NotSupported"));
		}
		check(fs->execute(YSSURI(), UFS::Operation::Read) == nullptr,
			QStringLiteral("request without uri returns null"));
		YSSFileSystemRequest invalidRequest;
		invalidRequest.setOperation(UFS::Operation::Unknown).setUri(uriOf("uri/whatever.txt"));
		check(fs->execute(invalidRequest) == nullptr, QStringLiteral("unknown operation returns null"));
		YSSFileSystemRequest missingTarget;
		missingTarget.setOperation(UFS::Operation::Copy).setUri(uriOf("uri/a.txt"));
		check(fs->execute(missingTarget) == nullptr, QStringLiteral("copy without target returns null"));
		const YSSURI same = uriOf("uri/same.txt");
		{
			ScopedReply reply(fs->copy(same, same));
			check(reply.fails(YSSFileError::ErrorType::InvalidConfiguration, "copy onto same uri"),
				QStringLiteral("same source and target rejected"));
		}
		waitTasksEmpty(fs, QStringLiteral("rejected"));
	}

	void testYssUriSemantics(UFS* fs) {
		check(ensureDir("uri"), QStringLiteral("create uri dir"));
		const QString rootPath = localPath("uri");
		const YSSURI root = YSSURI::fromLocalPath(rootPath);
		const YSSURI child = root.resolve("child.txt");
		check(child.isLocal() && child.isValid(), QStringLiteral("resolved local uri valid"));
		check(child.getPath().endsWith(QLatin1String("/child.txt")), QStringLiteral("local path normalized"));
		check(child.parent() == root, QStringLiteral("parent returns containing directory"));
		check(child.isUnder(root), QStringLiteral("child is under root"));
		check(child.isUnder(child), QStringLiteral("uri is under itself"));
		const YSSURI siblingPrefix = YSSURI::fromLocalPath(rootPath + "2/child.txt");
		check(!siblingPrefix.isUnder(root), QStringLiteral("prefix sibling is not under root"));
		check(child.relativePathTo(root) == QLatin1String("child.txt"), QStringLiteral("relativePathTo"));
		check(root.resolve(child.relativePathTo(root)) == child, QStringLiteral("resolve(relativePathTo) round trip"));
		check(root.resolve(QString()) == root, QStringLiteral("resolve empty returns self"));
		const YSSURI trailing = root.resolve(QStringLiteral("trail "));
		check(trailing.getFileName() == QLatin1String("trail "), QStringLiteral("resolve keeps trailing whitespace"));

		const YSSURI lower = YSSURI::fromLocalPath(rootPath.toLower() + QLatin1String("/CHILD.TXT"));
	#ifdef Q_OS_WIN
		check(child == lower, QStringLiteral("windows local equality is case-insensitive"));
		check(qHash(child) == qHash(lower), QStringLiteral("equal windows paths hash equally"));
	#else
		check(child != lower, QStringLiteral("non-windows local equality is case-sensitive"));
	#endif

		const YSSURI resourceA = YSSURI::fromString(QStringLiteral("qrc:/a/b"));
		const YSSURI resourceB = YSSURI::fromString(QStringLiteral(":/a/b"));
		check(resourceA.isResource() && resourceA == resourceB, QStringLiteral("qrc forms are equal"));
		check(resourceA.getResourcePath() == QLatin1String(":/a/b"), QStringLiteral("qrc canonical path"));
		check(resourceA.resolve(QStringLiteral("c.txt")).getResourcePath() == QLatin1String(":/a/b/c.txt"),
			QStringLiteral("qrc child resolve"));
		check(resourceA.resolve(QStringLiteral("../c.txt")).getResourcePath() == QLatin1String(":/a/c.txt"),
			QStringLiteral("qrc parent resolve"));
		check(!resourceA.resolve(QStringLiteral("../../..")).isValid(), QStringLiteral("qrc escape invalid"));
		const UFS::Capabilities resourceCaps = fs->getCapabilities(resourceA);
		check(resourceCaps.testFlag(UFS::ReadOnly) && resourceCaps.testFlag(UFS::PathCaseSensitive),
			QStringLiteral("qrc capabilities readonly and case-sensitive"));
		check(resourceCaps.testFlag(UFS::CanRead) && resourceCaps.testFlag(UFS::CanList)
			&& !resourceCaps.testFlag(UFS::CanWrite) && !resourceCaps.testFlag(UFS::CanRecycle),
			QStringLiteral("qrc capability bits"));

		const YSSURI ssh = YSSURI::fromSsh(QStringLiteral("user"), QStringLiteral("example.com"), 2222,
			QStringLiteral("/srv/data"));
		check(ssh.isRemote() && ssh.getUser() == QLatin1String("user") && ssh.getHost() == QLatin1String("example.com")
			&& ssh.getPort() == 2222, QStringLiteral("ssh fields"));
		check(YSSURI::fromString(ssh.toString()) == ssh, QStringLiteral("ssh toString round trip"));
		const YSSURI sshChild = ssh.resolve(QStringLiteral("file.txt"));
		check(sshChild.isUnder(ssh) && sshChild.relativePathTo(ssh) == QLatin1String("file.txt"),
			QStringLiteral("ssh child relationship"));
		check(YSSURI::fromSsh(QStringLiteral("user"), QStringLiteral("example.com"), 2222,
			QStringLiteral("/srv/data/file.txt")) == sshChild, QStringLiteral("ssh resolve result"));

		const YSSURI virtualA = YSSURI::fromVirtualPath(QStringLiteral("@test!name?{}"));
		check(virtualA.isVirtual() && virtualA.isValid(), QStringLiteral("virtual uri valid"));
		check(virtualA.getHost() == QLatin1String("test") && virtualA.getFileName() == QLatin1String("name"),
			QStringLiteral("virtual fields"));
		check(virtualA.getFileExt().isEmpty() && virtualA.getFileMainName() == QLatin1String("name"),
			QStringLiteral("virtual filename helpers"));
		check(YSSURI::fromString(virtualA.toString()) == virtualA, QStringLiteral("virtual toString round trip"));

		const UFS::Capabilities localCaps = fs->getCapabilities(child);
		check(localCaps.testFlag(UFS::CanRead) && localCaps.testFlag(UFS::CanWrite)
			&& localCaps.testFlag(UFS::CanList) && localCaps.testFlag(UFS::CanRemove)
			&& localCaps.testFlag(UFS::CanRename) && localCaps.testFlag(UFS::CanMakeDirectory),
			QStringLiteral("local capability bits"));
		check(fs->isReady(child), QStringLiteral("local uri ready"));
	}

	struct TestCase {
		const char* Name;
		void (*Fn)(UFS*);
	};
}

int main(int argc, char* argv[]) {
	QCoreApplication app(argc, argv);
	QTemporaryDir tempDir;
	if (!tempDir.isValid()) {
		logLine(QStringLiteral("cannot create temporary directory"));
		return 2;
	}
	gTempRoot = QDir::cleanPath(tempDir.path());
	UFS* fs = UFS::getInstance();
	const TestCase cases[] = {
		{ "LocalBasicOperations", &testLocalBasicOperations },
		{ "SyncAndStats", &testSyncAndStats },
		{ "SerializationAndLifecycle", &testSerializationAndLifecycle },
		{ "CopyMoveEdgeCases", &testCopyMoveEdgeCases },
		{ "CancelQueuedReplies", &testCancelQueuedReplies },
		{ "CrossBackendRelayFailure", &testCrossBackendRelayFailure },
		{ "Watchers", &testWatchers },
		{ "SshConnectionApi", &testSshConnectionApi },
		{ "RemoveSshConnectionAbortsPending", &testRemoveSshConnectionAbortsPending },
		{ "VirtualAndRejectedRequests", &testVirtualAndRejectedRequests },
		{ "YssUriSemantics", &testYssUriSemantics },
	};
	int failedCases = 0;
	for (const TestCase& testCase : cases) {
		gCurrent = QString::fromUtf8(testCase.Name);
		const int failedBefore = gFailed;
		logLine(QStringLiteral("RUN  ") + gCurrent);
		testCase.Fn(fs);
		const bool passed = gFailed == failedBefore;
		if (!passed) {
			++failedCases;
		}
		logLine((passed ? QStringLiteral("PASS ") : QStringLiteral("FAIL ")) + gCurrent);
	}
	logLine(QStringLiteral("%1 checks passed, %2 checks failed, %3 case(s) failed")
		.arg(gPassed).arg(gFailed).arg(failedCases));
	return failedCases == 0 ? 0 : 1;
}
