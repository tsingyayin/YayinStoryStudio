#ifndef Visindigo_Widgets_LiquidGlassEffect_h
#define Visindigo_Widgets_LiquidGlassEffect_h
#include <QtCore/qobject.h>
#include <QtCore/qpoint.h>
#include <QtCore/qrect.h>
#include <QtCore/qsize.h>
#include <QtGui/qcolor.h>
#include <QtGui/qimage.h>
#include <QtWidgets/qgraphicseffect.h>
#include "VICompileMacro.h"
class QApplication;
class QMenu;
namespace Visindigo::Widgets {
	class LiquidGlassEffectPrivate;
	class VisindigoAPI LiquidGlassEffect : public QGraphicsEffect {
		Q_OBJECT;
		Q_PROPERTY(qreal opacity READ opacity WRITE setOpacity)
	public:
		enum class EffectType {
			NormalDistort = 0x01,
			Blur = 0x02,
			RimLight = 0x04,
			GlobalRim = 0x08,
			DispersionDistort = 0x10,
				All = NormalDistort | Blur | RimLight | GlobalRim | DispersionDistort
		};
		Q_DECLARE_FLAGS(EffectTypes, EffectType);
		enum class BackgroundPolicy {
			Render,
			CustomImage
		};
		enum class PositionPolicy {
			ParentLocalGeometry,
			ParentGlobalGeometry,
			CustomGeometry
		};
	public:
		static QImage blurImage(const QImage& image, int radius);
		static QImage distortImage(const QImage& image, int radius, qreal dispersion = 0.0,
			qreal strength = 1.5, int borderRadius = 0, qreal energy = 0.5);
		static QImage colorMaskImage(const QImage& image, const QColor& color, qreal percent);
		static QImage drawDebugBackground(qint32 width, qint32 height);
		static QImage rimLightImage(const QImage& image, int borderRadius, const QPoint& mousePosition,
			int thickness, int range, const QColor& color, qreal intensity = 1.0, QRect* changedRect = nullptr);
		static QImage globalRimImage(const QImage& image, int borderRadius, const QPointF& lightDirection,
			int lightThickness, const QColor& lightColor, int shadowThickness, const QColor& shadowColor);
		static void applyForegroundAlpha(QWidget* widget, qreal alpha = 0.7);
	public:
		explicit LiquidGlassEffect(QWidget* parent = nullptr);
		~LiquidGlassEffect() override;
		void setEffectTypes(EffectTypes effects);
		void setBackgroundImage(const QImage& image);
		void setLiquidDistortRadius(int radius);
		void setLiquidDistortDispersion(qreal dispersion);
		void setLiquidDistortStrength(qreal strength);
		void setLiquidDistortEnergy(qreal energy);
		void setBorderRadius(int radius);
		void setColorMask(const QColor& color, qreal percent);
		void setPositionPolicy(PositionPolicy policy);
		void setCustomGeometry(const QRect& geometry);
		void setBackgroundPolicy(BackgroundPolicy policy);
		void setBlurRadius(int radius);
		void setRimLightColor(const QColor& color);
		void setRimLightThickness(int thickness);
		void setRimLightRange(int range);
		void setRimLightActivationDistance(int distance);
		void setGlobalRimLightDirection(const QPointF& direction);
		void setGlobalRimLightColor(const QColor& color);
		void setGlobalRimLightThickness(int thickness);
		void setGlobalRimShadowColor(const QColor& color);
		void setGlobalRimShadowThickness(int thickness);
		qreal opacity() const;
		void setOpacity(qreal opacity);
		virtual void draw(QPainter* painter) override;
		virtual bool eventFilter(QObject* watched, QEvent* event) override;
	private:
		LiquidGlassEffectPrivate* d;
	};
	Q_DECLARE_OPERATORS_FOR_FLAGS(LiquidGlassEffect::EffectTypes)

	class LiquidGlassMenuHelperPrivate;
	class VisindigoAPI LiquidGlassMenuHelper : public QObject {
		Q_OBJECT;
	public:
		explicit LiquidGlassMenuHelper(QObject* parent = nullptr);
		~LiquidGlassMenuHelper() override;
		static LiquidGlassMenuHelper* install(QApplication* app = nullptr);
		static LiquidGlassMenuHelper* instance();
		static void uninstall();
		static bool applyToMenu(QMenu* menu);
		static bool refreshMenu(QMenu* menu);
		void setPanelOpacity(qreal opacity);
		qreal panelOpacity() const;
		void setBorderRadius(int radius);
		int borderRadius() const;
		void setBlurRadius(int radius);
		int blurRadius() const;
		void setLiquidDistortRadius(int radius);
		int liquidDistortRadius() const;
		void setLiquidDistortStrength(qreal strength);
		qreal liquidDistortStrength() const;
		void setEffectTypes(LiquidGlassEffect::EffectTypes effects);
		LiquidGlassEffect::EffectTypes effectTypes() const;
	protected:
		bool eventFilter(QObject* watched, QEvent* event) override;
	private:
		LiquidGlassMenuHelperPrivate* d;
	};
}

#endif // Visindigo_Widgets_LiquidGlassEffect_h