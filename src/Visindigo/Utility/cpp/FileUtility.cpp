#include <functional>
#include <vector>
#include <QtCore/qbytearray.h>
#include <QtCore/qcoreapplication.h>
#include <QtCore/qdir.h>
#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qlist.h>
#include <QtCore/qprocess.h>
#include <QtCore/qregularexpression.h>
#include <QtCore/qset.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qtextstream.h>
#include <QtCore/qurl.h>
#include <QtCore/qcryptographichash.h>
#include <QtGui/qdesktopservices.h>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include "General/Log.h"
#include "Utility/FileOperation.h"
#include "Utility/FileUtility.h"
#define VI_ENUMSTR(enumName, enumValue) case enumName::enumValue: return #enumValue;

namespace {
	// 解析路径身份用于比较：把能打开的最长存在的祖先解析成真实路径（解开目录联接、
	// 符号链接、映射盘等别名），再接回不存在的尾段。无法解析时退回词法规范路径。
	QString resolvePathForComparison(const QString& path) {
		const QString absolute = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
		if (absolute.isEmpty()) {
			return absolute;
		}
#ifdef Q_OS_WIN
		auto tryFinalPath = [](const QString& candidate, QString* out) -> bool {
			const QString native = QDir::toNativeSeparators(candidate);
			auto open = [&native](DWORD access) -> HANDLE {
				return ::CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), access,
					FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
					OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
			};
			HANDLE handle = open(FILE_READ_ATTRIBUTES);
			if (handle == INVALID_HANDLE_VALUE) {
				handle = open(0);
			}
			if (handle == INVALID_HANDLE_VALUE) {
				return false;
			}
			std::vector<wchar_t> buffer(32768);
			const DWORD length = ::GetFinalPathNameByHandleW(handle, buffer.data(),
				static_cast<DWORD>(buffer.size()), FILE_NAME_NORMALIZED);
			::CloseHandle(handle);
			if (length == 0 || length >= buffer.size()) {
				return false;
			}
			QString resolved = QString::fromWCharArray(buffer.data(), static_cast<int>(length));
			if (resolved.startsWith(QStringLiteral("\\\\?\\UNC\\"), Qt::CaseInsensitive)) {
				resolved = QStringLiteral("\\\\") + resolved.mid(8);
			}
			else if (resolved.startsWith(QStringLiteral("\\\\?\\"), Qt::CaseInsensitive)) {
				resolved = resolved.mid(4);
			}
			*out = QDir::cleanPath(QDir::fromNativeSeparators(resolved));
			return true;
		};

		QString current = absolute;
		QStringList tail;
		while (!current.isEmpty()) {
			QString resolved;
			if (tryFinalPath(current, &resolved)) {
				for (int i = tail.size() - 1; i >= 0; --i) {
					resolved = QDir::cleanPath(resolved + QLatin1Char('/') + tail.at(i));
				}
				return resolved;
			}
			if (current == QStringLiteral("/")
				|| (current.size() == 3 && current.at(1) == QLatin1Char(':') && current.endsWith(QLatin1Char('/')))) {
				break;
			}
			const qsizetype slash = current.lastIndexOf(QLatin1Char('/'));
			if (slash <= 0) {
				break;
			}
			const QString name = current.mid(slash + 1);
			if (name.isEmpty()) {
				break;
			}
			tail.append(name);
			current = current.left(slash);
			if (current.size() == 2 && current.at(1) == QLatin1Char(':')) {
				current += QLatin1Char('/');
			}
		}
		return absolute;
#else
		QString current = absolute;
		QStringList tail;
		while (!current.isEmpty()) {
			const QFileInfo info(current);
			if (info.exists() || info.isSymLink()) {
				const QString canonical = info.canonicalFilePath();
				if (!canonical.isEmpty()) {
					QString resolved = QDir::cleanPath(canonical);
					for (int i = tail.size() - 1; i >= 0; --i) {
						resolved = QDir::cleanPath(resolved + QLatin1Char('/') + tail.at(i));
					}
					return resolved;
				}
			}
			if (current == QStringLiteral("/")) {
				break;
			}
			const qsizetype slash = current.lastIndexOf(QLatin1Char('/'));
			if (slash <= 0) {
				break;
			}
			const QString name = current.mid(slash + 1);
			if (name.isEmpty()) {
				break;
			}
			tail.append(name);
			current = current.left(slash);
		}
		return absolute;
#endif
	}
}

namespace Visindigo::Utility {
	class FileUtilityPrivate {
		friend class FileUtility;
	protected:
		static void logIfFailed(const QString& action, const QString& path, FileOperation::ErrorCode code, const QList<FileOperation::ErrorCode>& quietCodes = {}) {
			if (code == FileOperation::Success || quietCodes.contains(code)) {
				return;
			}
			vgErrorF << "Failed to " << action << ": " << path << ", error: " << FileOperation::errorCodeName(code);
		}
		static QString getCountingUnitStr(FileUtility::CountingUnit c) {
			switch (c)
			{
			case FileUtility::_0:
				return "";
				break;
				VI_ENUMSTR(FileUtility, K);
				VI_ENUMSTR(FileUtility, M);
				VI_ENUMSTR(FileUtility, G);
				VI_ENUMSTR(FileUtility, T);
				VI_ENUMSTR(FileUtility, P);
				VI_ENUMSTR(FileUtility, E);
				VI_ENUMSTR(FileUtility, Z);
				VI_ENUMSTR(FileUtility, Y);
			default:
				return "";
			}
		}
		static QString getReadableSize(double rawSize, FileUtility::BinarySizeUnit u, FileUtility::CountingUnit c, FileUtility::BinarySizeFormat f) {
			if (rawSize >= (int)f) {
				return getReadableSize(rawSize / (int)f, u, (FileUtility::CountingUnit)(c + 1), f);
			}
			else {
				QString suffix = QString::number(rawSize, 'f', 2);
				suffix += getCountingUnitStr(c);
				if (f == FileUtility::IEC && c != FileUtility::_0) {
					suffix += "i";
				}
				if (u == FileUtility::Byte) {
					suffix += "B";
				}
				else {
					suffix += "b";
				}
				return suffix;
			}
		}
	};

	/*!
		\class Visindigo::Utility::FileUtility
		\brief 此类为Yayin Story Studio 提供文件操作的相关函数.
		\since Visindigo 0.13.0
		\inmodule Visindigo

		这类所有函数都是静态函数，所以你不需要创建它的实例。

		总的来说，这里都是一些仅通过QDir、QFile、QFileInfo等文件系统相关类
		实现的函数。

		\warning 自0.17.0起，本类中涉及到实际读写、复制、移动和删除的函数已经废弃，
		它们只是转发到 Visindigo::Utility::FileOperation 中对应的实现上。
		FileOperation 通过 ErrorCode 报告错误，请优先使用新函数。
	*/

	/*!
		\enum Visindigo::Utility::FileUtility::BinarySizeFormat
		此枚举用于表示文件大小的单位
		\since Visindigo 0.13.0
		\value IEC 二进制单位
		\value SI 十进制单位

		以IEC为单位的文件大小单位是基于1024的，而以SI为单位的文件大小单位是基于1000的。
		前者会产生KiB、MiB、GiB等单位，而后者会产生KB、MB、GB等单位。
		请注意，虽然在日常使用中我们经常将KB、MB等单位误用来表示基于1024的单位，
		但实际上它们应该是基于1000的单位，这是微软的黑锅。
	*/

	/*!
		\enum Visindigo::Utility::FileUtility::BinarySizeUnit
		此枚举用于表示文件大小的单位
		\since Visindigo 0.13.0
		\value bit 位
		\value Byte 字节
		\value Char 字符，与Byte相同
	*/

	/*!
		\enum Visindigo::Utility::FileUtility::CountingUnit
		此枚举用于表示文件大小的单位
		\since Visindigo 0.13.0
		\value _0 （无单位）
		\value K 千
		\value M 兆
		\value G 吉
		\value T 太
		\value P 拍
		\value E 艾
		\value Z 泽
		\value Y 尧
	*/

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径

		return 以行列表的形式读取文件的内容。如果文件不存在或无法打开，则返回一个空列表。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::readLines()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只把错误记录到日志并返回空值。
	*/
	QStringList FileUtility::readLines(const QString& filePath) {
		FileOperation::Errorable<QStringList> result = FileOperation::readLines(filePath);
		if (!result) {
			FileUtilityPrivate::logIfFailed("read lines from", filePath, result.error(), { FileOperation::FileNotFound });
			return QStringList();
		}
		return result.value();
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径

		读取文件的所有内容。如果文件不存在或无法打开，则返回一个空字符串。
		return 包含所有文本内容的QString。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::readAll()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只把错误记录到日志并返回空值。
	*/
	QString FileUtility::readAll(const QString& filePath) {
		FileOperation::Errorable<QString> result = FileOperation::readAll(filePath);
		if (!result) {
			FileUtilityPrivate::logIfFailed("read file", filePath, result.error(), { FileOperation::FileNotFound });
			return QString();
		}
		return result.value();
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径

		读取文件的所有内容。如果文件不存在或无法打开，则返回一个空QByteArray。
		return 包含所有内容的QByteArray。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::readBinary()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只把错误记录到日志并返回空值。
	*/
	QByteArray FileUtility::readByteArray(const QString& filePath) {
		FileOperation::Errorable<QByteArray> result = FileOperation::readBinary(filePath);
		if (!result) {
			FileUtilityPrivate::logIfFailed("read binary file", filePath, result.error(), { FileOperation::FileNotFound });
			return QByteArray();
		}
		return result.value();
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径
		\a lines 需要保存的行列表
		\a joinLine 行连接符

		将QStringList保存到文件中

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::saveLines()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只把错误记录到日志。
	*/
	void FileUtility::saveLines(const QString& filePath, const QStringList& lines, const QString& joinLine) {
		FileUtilityPrivate::logIfFailed("save lines to", filePath, FileOperation::saveLines(filePath, lines, joinLine));
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径
		\a data 需要保存的数据

		将QString保存到文件中

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::saveAll()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只把错误记录到日志。
	*/
	void FileUtility::saveAll(const QString& filePath, const QString& data) {
		FileUtilityPrivate::logIfFailed("save file", filePath, FileOperation::saveAll(filePath, data));
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径
		\a data 需要保存的数据

		将QByteArray保存到文件中

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::saveBinary()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只把错误记录到日志。
	*/
	void FileUtility::saveByteArray(const QString& filePath, const QByteArray& data) {
		FileUtilityPrivate::logIfFailed("save binary file", filePath, FileOperation::saveBinary(filePath, data));
	}

	/*!
		\since Visindigo 0.13.0
		\a root 根目录
		\a exts 文件扩展名，这exts应形如 "*.ext1"、"*.ext2"、"*.ext3"，请务必注意星号。
		\a considerSubFolder 是否考虑子目录

		过滤指定目录下的文件。

		return 一个QStringList，包含了所有符合条件的文件的绝对路径。
	*/
	QStringList FileUtility::fileFilter(const QString& root, const QStringList& exts, bool considerSubFolder) {
		QDirListing list(root, exts, (considerSubFolder ? QDirListing::IteratorFlag::Recursive : QDirListing::IteratorFlag::Default) | QDirListing::IteratorFlag::FilesOnly);
		QStringList files;
		for (auto li : list) {
			files.append(li.absoluteFilePath());
		}
		return files;
	}

	/*!
		\since Visindigo 0.14.0
		\a root 根目录
		\a considerSubFolder 是否考虑子目录。请注意，这个函数的considerSubFolder默认为false，与fileFilter不同。

		获取指定目录下的文件夹。

		return 一个QStringList，包含了所有符合条件的文件夹的绝对路径。
	*/
	QStringList FileUtility::folderFilter(const QString& root, bool considerSubFolder) {
		QDirListing list(root, QStringList(), (considerSubFolder ? QDirListing::IteratorFlag::Recursive : QDirListing::IteratorFlag::Default) | QDirListing::IteratorFlag::DirsOnly);
		QStringList folders;
		for (auto li : list) {
			folders.append(li.absoluteFilePath());
		}
		return folders;
	}

	/*!
		\since Visindigo 0.13.0
		\a root 根目录或文件路径

		return 指定目录下所有内容的总字节数；\a root 本身是文件或链接时返回它的大小。
		路径不存在时返回 0。

		自0.18起，统计包含隐藏项，但不包括符号链接与目录联接，以避免无限递归。
	*/
	qint64 FileUtility::sizeBytes(const QString& root) {
		const QFileInfo info(root);
		if (!info.exists() && !info.isSymLink()) {
			return 0;
		}
		if (info.isSymLink() || FileUtility::isReparsePoint(root) || !info.isDir()) {
			return info.size() > 0 ? info.size() : 0;
		}
		qint64 total = 0;
		const QFileInfoList children = QDir(root).entryInfoList(
			QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);
		for (const QFileInfo& child : children) {
			total += sizeBytes(child.absoluteFilePath());
		}
		return total;
	}

	/*!
		\since Visindigo 0.13.0
		\a bytes 字节数
		\a u 单位
		\a f 格式

		获取指定字节数的可读大小，
		return 一个QString，包含了可读大小和单位，例如"1.23MB"。
	*/
	QString FileUtility::readableSize(qint64 bytes, BinarySizeUnit u, BinarySizeFormat f) {
		return FileUtilityPrivate::getReadableSize(bytes, u, CountingUnit::_0, f);
	}

	/*!
		\since Visindigo 0.13.0
		\a path 路径

		打开指定路径的资源管理器。
		从0.15.0开始，这个函数在Windows上进行优化：如果路径是一个文件，则会额外选中该文件。
	*/
	void FileUtility::openExplorer(const QString& path) {
#ifndef Q_OS_WIN
		QDesktopServices::openUrl(QUrl::fromLocalFile(path));
#else
		QFileInfo fileInfo(path);
		if (fileInfo.isDir()) {
			QDesktopServices::openUrl(QUrl::fromLocalFile(path));
		}
		else if (fileInfo.isFile()) {
			QString absPath = fileInfo.absoluteFilePath().replace("/", "\\");
			QString cmd = "explorer /select,\"" + absPath + "\"";
			QProcess::startDetached("explorer.exe", {"/select,\"" + absPath + "\""});
			// system(("explorer /select,\"" + absPath + "\"").toStdString().c_str());
		}
#endif
	}

	/*!
		\since Visindigo 0.13.0
		\a url 链接

		打开指定链接的浏览器。
	*/
	void FileUtility::openBrowser(const QString& url) {
		QDesktopServices::openUrl(QUrl(url));
	}

	/*!
		\since Visindigo 0.13.0
		\a name 文件名
		\a replace 替换字符

		将文件名中的非法字符替换为指定字符
		return 返回合法的文件名。

		这个函数不验证用于替换的字符是否合法，请务必保证它合法，否则可能会得到一个仍然非法的文件名。

		从0.17.0开始，此函数统一按最严格的规则（Windows）过滤字符，
		以保证产出在任何平台（Windows/Linux/macOS）上都是合法文件名；
		同时额外处理了Windows的保留设备名（CON/PRN/AUX/NUL/COM1-9/LPT1-9）
		以及不允许以空格或点结尾的规则。

		\note 0.17.0之前，此函数错误地命名为toLegelFileName。
	*/
	QString FileUtility::toLegalFileName(const QString& name, const QString& replace) {
		QString legalName = name;
		legalName.replace(QRegularExpression(R"([\\/:*?"<>|\s!@$\x00-\x1f])"), replace);
		legalName.replace(QRegularExpression(R"([. ]+$)"), "");
		const QString stem = QFileInfo(legalName).completeBaseName();
		static const QRegularExpression deviceNameRe(R"(^(?:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$)", QRegularExpression::CaseInsensitiveOption);
		if (deviceNameRe.match(stem).hasMatch()) {
			legalName = (replace.isEmpty() ? QStringLiteral("_") : replace) + legalName;
		}
		return legalName;
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径

		return 指定文件是否存在
	*/
	bool FileUtility::isFileExist(const QString& filePath) {
		QFile file(filePath);
		return file.exists();
	}

	/*!
		\since Visindigo 0.13.0
		\a dirPath 目录路径

		return 指定目录是否存在
	*/
	bool FileUtility::isDirExist(const QString& dirPath) {
		QDir dir(dirPath);
		return dir.exists();
	}

	/*!
		\since Visindigo 0.13.0
		\a dirPath 目录路径

		return 指定目录是否为空。如果目录不存在，则返回false。
	*/
	bool FileUtility::isDirEmpty(const QString& dirPath) {
		QDir dir(dirPath);
		if (!dir.exists()) {
			return false;
		}
		return dir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty();
	}

	/*!
		\since Visindigo 0.13.0
		\a dirPath 目录路径

		创建指定目录，

		return 是否创建成功。
	*/
	bool FileUtility::createDir(const QString& dirPath) {
		QDir dir(dirPath);
		if (dir.exists()) {
			return true;
		}
		return dir.mkpath(".");
	}

	/*!
		\since Visindigo 0.13.0
		\a startWith 起始路径
		\a path 绝对路径

		return 如果path以startWith开头，相对于startWith的路径，否则返回path。
	*/
	QString FileUtility::getRelativeIfStartWith(const QString& startWith, const QString& path) {
		if (path.startsWith(startWith)) {
			QDir dir(startWith);
			return "./" + dir.relativeFilePath(path);
		}
		else {
			return path;
		}
	}

	/*!
		\since Visindigo 0.13.0
		\a argv 程序启动时输入main的参数

		return 程序所在目录的绝对路径。
	*/
	QString FileUtility::getProgramPath(char** argv) {
		if (argv == nullptr) {
			QFileInfo fileInfo(QCoreApplication::applicationFilePath());
			return fileInfo.absolutePath();
		}
		else {
			QString appPath = QString::fromUtf8(argv[0]);
			return QFileInfo(appPath).absolutePath();
		}
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径

		return 指定文件的创建时间，返回一个QDateTime。如果文件不存在，则返回一个无效的QDateTime。
	*/
	QDateTime FileUtility::getFileCreateTime(const QString& filePath) {
		QFileInfo fileInfo(filePath);
		if (!fileInfo.exists()) {
			return QDateTime();
		}
		return fileInfo.birthTime();
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径

		return 指定文件的修改时间，返回一个QDateTime。如果文件不存在，则返回一个无效的QDateTime。
	*/
	QDateTime FileUtility::getFileModifyTime(const QString& filePath) {
		QFileInfo fileInfo(filePath);
		if (!fileInfo.exists()) {
			return QDateTime();
		}
		return fileInfo.lastModified();
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径

		return 指定文件的访问时间，返回一个QDateTime。如果文件不存在，则返回一个无效的QDateTime。
	*/
	QDateTime FileUtility::getFileAccessTime(const QString& filePath) {
		QFileInfo fileInfo(filePath);
		if (!fileInfo.exists()) {
			return QDateTime();
		}
		return fileInfo.lastRead();
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 文件路径
		\a moveToTrash 是否移动到回收站

		删除指定文件，如果moveToTrash为true，则移动到回收站，否则直接删除。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::deleteFile()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只在失败时记录日志。
	*/
	void FileUtility::deleteFile(const QString& filePath, bool moveToTrash) {
		FileUtilityPrivate::logIfFailed("delete file", filePath,
			FileOperation::deleteFile(filePath, moveToTrash), { FileOperation::FileNotFound });
	}

	/*!
		\since Visindigo 0.13.0
		\a srcPath 源文件路径
		\a dstPath 目标文件路径
		\a rinse 是否使用漂洗的方式复制文件
		\a overwrite 是否覆盖已存在的目标文件

		复制文件，如果rinse为true，则使用漂洗的方式复制文件，否则使用QFile::copy()，如果overwrite为true，则覆盖已存在的目标文件，否则不进行复制。

		漂洗模式只忠实传递文件本体的二进制数据，不从源文件读取任何元数据，也不写入任何元数据到目标文件，
		因此在某些特殊情况下可能会得到一个与源文件不同的目标文件，例如当源文件具有特殊权限时，目标文件可能会得到默认权限；
		当源文件具有特殊属性时，目标文件可能不会继承这些属性；当源文件具有特殊时间戳时，目标文件可能会得到当前时间戳。

		这对于从qrc编译到二进制文件内的资源文件向外部复制时很有用，因为qrc资源文件会自动设为只读，
		并且具有特殊的权限和属性，使用漂洗模式复制可以得到一个正常的可读写文件。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::copyFile()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只在失败时记录日志。
	*/
	void FileUtility::copyFile(const QString& srcPath, const QString& dstPath, bool rinse, bool overwrite) {
		FileUtilityPrivate::logIfFailed("copy file " + srcPath + " to", dstPath,
			FileOperation::copyFile(srcPath, dstPath, rinse, overwrite),
			{ FileOperation::FileNotFound, FileOperation::NameConflict });
	}

	/*!
		\since Visindigo 0.16.0
		\a srcPath 源文件路径
		\a dstPath 目标文件路径
		\a rinse 是否使用漂洗的方式移动文件
		\a overwrite 是否覆盖已存在的目标文件

		移动文件。如果overwrite为true，则覆盖已存在的目标文件，否则不进行移动。

		当rinse为false时，使用QFile::rename()直接重命名移动；当rinse为true时，
		先漂洗复制再删除源文件，适用于跨卷移动或需要剥离元数据的场景。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::moveFile()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只在失败时记录日志。
	*/
	void FileUtility::moveFile(const QString& srcPath, const QString& dstPath, bool rinse, bool overwrite) {
		FileUtilityPrivate::logIfFailed("move file " + srcPath + " to", dstPath,
			FileOperation::moveFile(srcPath, dstPath, rinse, overwrite),
			{ FileOperation::FileNotFound, FileOperation::NameConflict });
	}

	/*!
		\since Visindigo 0.16.0
		\a dirPath 目录路径
		\a exclude 排除的文件或目录列表

		直接删除指定目录及其所有内容。如果目录不存在，则不做任何操作。
		由于Qt未提供统一的将整个文件夹挪动到回收站的接口，因此此函数不提供移动到回收站的选项。
		对于dirPath中的文件或目录，如果它们在exclude列表中，则不会被删除。

		\note 此函数会递归删除目录中的所有文件和子目录，请谨慎使用。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::deleteDir()。
		不过新函数没有exclude参数，所以这个函数仍然保留自己的实现，并没有重定向到FileOperation。
	*/
	void FileUtility::deleteDir(const QString& dirPath, const QStringList& exclude) {
		QDir root(dirPath);
		if (!root.exists()) {
			return;
		}

		QSet<QString> excludeSet;
		for (const QString& path : exclude) {
			const QString key = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
			if (!key.isEmpty()) {
				excludeSet.insert(key);
			}
		}

		std::function<void(const QDir&)> removeContents = [&](const QDir& dir) {
			if (excludeSet.contains(QDir::cleanPath(dir.absolutePath()))) {
				return;
			}
			const QFileInfoList entries = dir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);
			for (const QFileInfo& entry : entries) {
				if (excludeSet.contains(QDir::cleanPath(entry.absoluteFilePath()))) {
					continue;
				}
				const bool isLink = entry.isSymLink() || FileUtility::isReparsePoint(entry.absoluteFilePath());
				if (entry.isDir() && !isLink) {
					removeContents(QDir(entry.absoluteFilePath()));
				}
				else if (isLink) {
					FileUtility::removeFileOrLink(entry.absoluteFilePath());
				}
				else {
					QFile::remove(entry.absoluteFilePath());
				}
			}
			dir.rmdir(QDir::cleanPath(dir.absolutePath()));
		};
		removeContents(root);
	}

	/*!
		\since Visindigo 0.16.0
		\a path 文件或目录路径

		将指定的文件或目录移动到回收站。如果路径不存在，则不做任何操作。
		这个函数实质上是调用了QFile::moveToTrash()，因此在不同平台上可能有不同的行为。

		移动失败时返回空字符串。成功时返回的是原路径——文件进回收站后的位置无法由系统反查，
		因此调用方只能把它当作"这次操作成功了"的凭据，不能当作之后还能用来访问文件的路径。
	*/
	QString FileUtility::moveToTrash(const QString& path) {
		QFile file(path);
		if (not file.exists()) {
			return QString();
		}
		if (not file.moveToTrash()) {
			vgErrorF << "Failed to move to trash:" << path << ", error: " << file.error();
			return QString();
		}
		return file.fileName();
	}

	/*!
		\since Visindigo 0.16.0
		\a srcPath 源目录路径
		\a dstPath 目标目录路径
		\a rinse 是否使用漂洗的方式复制文件
		\a overwrite 是否覆盖已存在的目标文件

		复制整个目录。此函数会遍历源目录中的所有文件，并对每个文件调用copyFile()。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::copyDir()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只在失败时记录日志。
	*/
	void FileUtility::copyDir(const QString& srcPath, const QString& dstPath, bool rinse, bool overwrite) {
		FileUtilityPrivate::logIfFailed("copy directory " + srcPath + " to", dstPath,
			FileOperation::copyDir(srcPath, dstPath, rinse, overwrite),
			{ FileOperation::FileNotFound, FileOperation::DirNotFound, FileOperation::NameConflict });
	}

	/*!
		\since Visindigo 0.16.0
		\a srcPath 源目录路径
		\a dstPath 目标目录路径
		\a rinse 是否使用漂洗的方式移动文件
		\a overwrite 是否覆盖已存在的目标文件

		移动整个目录。此函数会遍历源目录中的所有文件，并对每个文件调用moveFile()。
		移动完成后会删除空的源目录结构。

		\warning 自0.17.0起，此函数已废弃，改用 Visindigo::Utility::FileOperation::moveDir()。
		新函数通过返回值报告错误，而这个函数为了兼容旧行为，只在失败时记录日志。
	*/
	void FileUtility::moveDir(const QString& srcPath, const QString& dstPath, bool rinse, bool overwrite) {
		FileUtilityPrivate::logIfFailed("move directory " + srcPath + " to", dstPath,
			FileOperation::moveDir(srcPath, dstPath, rinse, overwrite),
			{ FileOperation::FileNotFound, FileOperation::DirNotFound, FileOperation::NameConflict });
	}

	/*!
		\since Visindigo 0.17.0
		\a path 文件或目录路径
		\a dir 目录路径

		return path是否在dir目录下（包括子目录）。如果path或dir不存在，则返回false。
	*/
	bool FileUtility::isPathInDir(const QString& path, const QString& dir) {
		QFileInfo pathInfo(path);
		QFileInfo dirInfo(dir);
		if (not pathInfo.exists() || not dirInfo.exists() || not dirInfo.isDir()) {
			return false;
		}
		QString absPath = QDir::cleanPath(pathInfo.absoluteFilePath());
		QString absDir = QDir::cleanPath(dirInfo.absoluteFilePath());
		return absPath.startsWith(absDir + QDir::separator());
	}

	/*!
		\since Visindigo 0.18.0
		\a path 文件或目录路径
		\a dir 目录路径

		return path 等于 dir 或位于 dir 之下时返回 true。
		比较使用规范后的绝对路径比较，并尊重大小写。与 isPathInDir() 相比，
		本函数不要求路径是实际存在的。
		存在的前缀会解析真实路径，因此通过目录联接、符号链接或映射盘指向同一目录的
		别名也会被识别为同一棵子树。
	*/
	bool FileUtility::isPathUnder(const QString& path, const QString& dir) {
		if (path.isEmpty() || dir.isEmpty()) {
			return false;
		}
		const QString cleanPath = resolvePathForComparison(path);
		const QString cleanDir = resolvePathForComparison(dir);
		const Qt::CaseSensitivity cs = isPathCaseSensitive() ? Qt::CaseSensitive : Qt::CaseInsensitive;
		if (cleanPath.compare(cleanDir, cs) == 0) {
			return true;
		}
		QString prefix = cleanDir;
		if (!prefix.endsWith(QLatin1Char('/'))) {
			prefix += QLatin1Char('/');
		}
		return cleanPath.startsWith(prefix, cs);
	}

	/*!
		\since Visindigo 0.18.0

		return 当前平台的路径是否区分大小写。Windows 为 false，其余平台为 true。
	*/
	bool FileUtility::isPathCaseSensitive() {
	#ifdef Q_OS_WIN
		return false;
	#else
		return true;
	#endif
	}

	/*!
		\since Visindigo 0.18.0
		\a path 文件或目录路径

		return 该路径是否为 Windows 的重解析点（符号链接、目录联接等）。在其余平台上恒为 false。

		提出此函数，是由于QFileInfo::isSymLink()不能正确处理 Windows 的目录联接。
	*/
	bool FileUtility::isReparsePoint(const QString& path) {
	#ifdef Q_OS_WIN
		if (path.isEmpty()) {
			return false;
		}
		const QString native = QDir::toNativeSeparators(path);
		const DWORD attributes = ::GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
	#else
		Q_UNUSED(path);
		return false;
	#endif
	}

	/*!
		\since Visindigo 0.18.0
		\a path 文件或目录路径

		return 该位置能否把文件移入回收站。

		在 Windows 上，只有固定卷和可移动卷才支持回收站；网络卷、光盘、虚拟磁盘等不支持回收站，
		因此回收站实际上并不总是可用。

		\note 此函数只按卷类型判断，不检查路径本身是否存在。如果一个可以存在的卷被手动设置了0字节的回收站大小，
		则此函数仍然会返回true，但实际移动到回收站时将会失败。
	*/
	bool FileUtility::canMoveToTrash(const QString& path) {
		if (path.isEmpty()) {
			return false;
		}
	#ifdef Q_OS_WIN
		const QString native = QDir::toNativeSeparators(path);
		if (native.size() < 2) {
			return false;
		}
		QString root = native.left(3);
		if (!root.endsWith(QLatin1Char('\\'))) {
			root = native.left(2) + QLatin1Char('\\');
		}
		const UINT type = ::GetDriveTypeW(reinterpret_cast<LPCWSTR>(root.utf16()));
		return type == DRIVE_FIXED || type == DRIVE_REMOVABLE;
	#else
		Q_UNUSED(path);
		return true;
	#endif
	}

	/*!
		\since Visindigo 0.18.0
		\a path 文件或链接路径

		删除目标。当目标属于链接时，只删除链接本身。

		return 删除成功返回 true。
	*/
	bool FileUtility::removeFileOrLink(const QString& path) {
		if (!FileUtility::isReparsePoint(path)) {
			return QFile::remove(path);
		}
	#ifdef Q_OS_WIN
		const QString native = QDir::toNativeSeparators(path);
		// 目录联接用 RemoveDirectoryW 才只删链接；符号链接两者皆可。
		if (::RemoveDirectoryW(reinterpret_cast<LPCWSTR>(native.utf16()))) {
			return true;
		}
		return ::DeleteFileW(reinterpret_cast<LPCWSTR>(native.utf16())) != 0;
	#else
		return QFile::remove(path);
	#endif
	}

	/*!
		\since Visindigo 0.17.0
		\a filePath 文件路径
		
		return 指定文件的MD5值，如果文件不存在，则返回空字符串。
	*/
	QString FileUtility::getFileMD5(const QString& filePath) {
		QFile file(filePath);
		if (!file.exists()) {
			return QString();
		}
		if (!file.open(QIODevice::ReadOnly)) {
			return QString();
		}
		QCryptographicHash hash(QCryptographicHash::Md5);
		if (hash.addData(&file)) {
			return hash.result().toHex();
		}
		else {
			return QString();
		}
	}
}