#ifndef Visindigo_Utility_FileUtility_h
#define Visindigo_Utility_FileUtility_h
#include "VICompileMacro.h"
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
// Forward declarations
class QByteArray;
class QDateTime;
// Main
namespace Visindigo::Utility {
	class VisindigoAPI FileUtility {
	public:
		enum BinarySizeFormat { // The number of this enum can't be changed, as it is used in calculation directly
			IEC = 1024,
			SI = 1000,
		};
		enum BinarySizeUnit { // The number of this enum can't be changed, as it is used in calculation directly
			bit = 1,
			Byte = 8,
			Char = Byte
		};
		enum CountingUnit { // The number of this enum can't be changed, as it is used in calculation directly
			_0 = 1, K, M, G, T, P, E, Z, Y
		};
	public:
		static QStringList readLines(const QString& filePath);
		static QString readAll(const QString& filePath);
		static QByteArray readByteArray(const QString& filePath);
		static void saveLines(const QString& filePath, const QStringList& data, const QString& joinLine = "\n");
		static void saveAll(const QString& filePath, const QString& data);
		static void saveByteArray(const QString& filePath, const QByteArray& data);
		static QStringList fileFilter(const QString& root, const QStringList& exts, bool considerSubFolder = true);
		static QStringList folderFilter(const QString& root, bool considerSubFolder = false);
		static qint64 sizeBytes(const QString& root);
		static QString readableSize(qint64 bytes, BinarySizeUnit u = Byte, BinarySizeFormat f = IEC);
		static void openExplorer(const QString& path);
		static void openBrowser(const QString& url);
		static QString toLegalFileName(const QString& name, const QString& replace = "_");
		static bool isFileExist(const QString& filePath);
		static bool isDirExist(const QString& dirPath);
		static bool isDirEmpty(const QString& dirPath);
		static bool createDir(const QString& dirPath);
		static QString getRelativeIfStartWith(const QString& abs_startWith, const QString& abs_path);
		static QString getProgramPath(char** argv = nullptr);
		static QDateTime getFileCreateTime(const QString& filePath);
		static QDateTime getFileModifyTime(const QString& filePath);
		static QDateTime getFileAccessTime(const QString& filePath);
		static void deleteFile(const QString& filePath, bool moveToTrash = true);
		static void copyFile(const QString& srcPath, const QString& dstPath, bool rinse = true, bool overwrite = false);
		static void moveFile(const QString& srcPath, const QString& dstPath, bool rinse = true, bool overwrite = false);
		static void deleteDir(const QString& dirPath, const QStringList& exclude);
		static QString moveToTrash(const QString& path);
		static void copyDir(const QString& srcPath, const QString& dstPath, bool rinse = true, bool overwrite = false);
		static void moveDir(const QString& srcPath, const QString& dstPath, bool rinse = true, bool overwrite = false);
		static bool isPathInDir(const QString& path, const QString& dir);
		static bool isPathUnder(const QString& path, const QString& dir);
		static bool isPathCaseSensitive();
		static QString getFileMD5(const QString& filePath);
	public:
		// 链接与回收站相关的平台差异
		static bool isReparsePoint(const QString& path);
		static bool canMoveToTrash(const QString& path);
		static bool removeFileOrLink(const QString& path);
	};
}

#endif // Visindigo_Utility_FileUtility_h