#ifndef Plugin_YSSGit_YSSGitCompileMacro_h
#define Plugin_YSSGit_YSSGitCompileMacro_h
#ifdef _MSC_VER
#define YSSGitAPI __declspec(dllimport)
#ifdef YSSGIT_DEVELOPMENT
#undef YSSGitAPI
#define YSSGitAPI
#endif
#ifdef YSSGIT_EXPORT
#undef YSSGitAPI
#define YSSGitAPI __declspec(dllexport)
#endif
#else
#define YSSGitAPI
#endif
#endif // Plugin_YSSGit_YSSGitCompileMacro_h
