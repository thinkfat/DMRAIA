#pragma once
#include <QCoreApplication>
#include "session.hpp"
#include <QPainter>
#include <QMouseEvent>
#include <QImage>
#include <QStringList>
#include <QLocale>
#include <QPainterPath>
#include <QRegion>
#include <QWidget>
#include <cmath>
#include <algorithm>

class Plots : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(Plots)
    std::shared_ptr<const dmr::DisplayFrame> frame;
    QImage water,eye;
    const QColor border{"#0c1320"},bg{"#101823"},grid{"#344352"},ink{"#dce8f4"},trace{"#45d2da"};
    static constexpr int panelMargin=5, xTickHalfWidth=23;
    static constexpr int xAxisTitleOffset=25, xAxisTitleHeight=19;
    static constexpr int xAxisTitleBottom=xAxisTitleOffset+xAxisTitleHeight;
    QRectF axes(QPainter& p,QRectF panel,const QString& title,const QString& unit,
                QStringList xs,QStringList ys,int footer=0,int yLabelWidth=38) {
        p.fillRect(panel,bg);p.setPen(ink);
        p.drawText(panel.adjusted(1,4,-1,-1),Qt::AlignHCenter|Qt::AlignTop,title);
        auto r=panel.adjusted(yLabelWidth+3,31,-xTickHalfWidth,-43-footer);
        for(int i=0;i<xs.size();++i){
            double x=r.left()+r.width()*i/(xs.size()-1);
            p.setPen(grid);p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
            p.setPen(ink);p.drawText(QRectF(x-xTickHalfWidth,r.bottom()+7,2*xTickHalfWidth,18),Qt::AlignCenter,xs[i]);
        }
        for(int i=0;i<ys.size();++i){
            double y=r.top()+r.height()*i/(ys.size()-1);
            p.setPen(grid);p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));
            p.setPen(ink);p.drawText(QRectF(panel.left(),y-9,yLabelWidth,18),Qt::AlignRight|Qt::AlignVCenter,ys[i]);
        }
        p.drawText(QRectF(r.left(),r.bottom()+xAxisTitleOffset,r.width(),xAxisTitleHeight),Qt::AlignCenter,unit);
        return r;
    }
public:
    explicit Plots(dmr::PlotScale scale):scale(scale) {setMouseTracking(true);}
private:
    const dmr::PlotScale scale;
    std::optional<QPointF> cursorPoint;
    std::optional<double> hoverLevel(const QRectF& area) const {
        if(!cursorPoint || !frame || frame->water_power.empty() ||
           area.isEmpty() || !area.contains(*cursorPoint)) return {};
        // Map logical screen pixel centres through the same nearest-neighbour
        // transformation as the displayed image. Clip to populated history.
        double sum=0;
        int count=0;
        for(int y=-5;y<5;++y){
            double v=(std::floor(cursorPoint->y())+y+.5-area.top())/area.height();
            if(v<0 || v>=1) continue;
            const auto& row=*frame->water_power[size_t(v*frame->water_power.size())];
            for(int x=-5;x<5;++x){
                double u=(std::floor(cursorPoint->x())+x+.5-area.left())/area.width();
                if(u<0 || u>=1) continue;
                sum+=row[size_t(u*row.size())];
                ++count;
            }
        }
        if(!count) return {};
        return 10*std::log10(std::max(1e-30,sum/count));
    }
    double spectrumTop() const {
        if(!frame || !frame->has_spectrum) return -50;
        double peak=scale.noise_floor;
        const int bins=int(frame->spectrum.size());
        for(int i=0;i<bins;++i){
            if(std::abs(dmr::Spectrum::frequency(i,bins))<=12500)
                peak=std::max(peak,double(frame->spectrum[i]));
        }
        return std::clamp(peak+8.,scale.noise_floor+10.,0.);
    }
public:
    void set(std::shared_ptr<const dmr::DisplayFrame> next) {
        if(frame==next) return;
        // Release views before their backing snapshot. All pixels remain immutable.
        eye={};water={};frame=std::move(next);
        if(frame){
            if(!frame->eye_pixels.empty())
                eye=QImage(reinterpret_cast<const uchar*>(frame->eye_pixels.data()),480,300,
                           480*4,QImage::Format_RGB32);
            if(frame->water_rows){
                water=QImage(reinterpret_cast<const uchar*>(frame->water_pixels.data()),512,
                             int(frame->water_rows),512*4,QImage::Format_RGB32);
            }
        }
        update();
    }
protected:
    void mouseMoveEvent(QMouseEvent* e) override {cursorPoint=e->position();update();}
    void leaveEvent(QEvent*) override {cursorPoint.reset();update();}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        double w=(width()-6)/2.,h=(height()-6)/2.;
        QRegion plotContents;
        auto panel=[&](double x,double y){
            const QRectF outer(x,y,w,h);
            p.fillRect(outer,border);
            const auto inner=outer.adjusted(panelMargin,panelMargin,-panelMargin,-panelMargin);
            plotContents+=inner.toRect();
            return inner;
        };
        const auto spectrumPanel=panel(0,0);
        const auto waterfallPanel=panel(w+6,0);
        const auto eyePanel=panel(0,h+6);
        const auto histogramPanel=panel(w+6,h+6);
        p.setClipRegion(plotContents);
        QStringList freq;
        for(double khz:{-12.5,-6.25,0.,6.25,12.5}) freq << locale().toString(khz);
        // Keep the spectrum geometry and palette in digital units. Apply the
        // calibration only to the values presented on the absolute power scale.
        const auto calibration=frame ? frame->power_calibration_offset_db : scale.calibration.offset_for({});
        const double offset=calibration.value_or(0.);
        const QString powerUnit=calibration ? "dBm" : "dBFS";
        const QString densityUnit=powerUnit+"/Hz";
        const auto format=[&](double value,int precision){
            return std::isfinite(value) ? locale().toString(value,'f',precision) : QStringLiteral("—");
        };
        QString metrics=tr("Channel power (±%L1 kHz)  %2 %3")
            .arg(6.25).arg(frame && frame->has_spectrum ? format(frame->channel_dbfs+offset,1) : QStringLiteral("—"),
                           powerUnit);
        if(frame && frame->bands){
            const auto& bands=*frame->bands;
            metrics+=tr("\nOBW99 (±10 kHz)  %1 kHz    ACP lower / upper  %2 / %3 dBc"
                        "\nOut-of-channel power (noise-corrected)  %4 dBc")
                .arg(format(bands.obw/1000,2),format(bands.lower_acp,1),
                     format(bands.upper_acp,1),format(bands.out_of_channel,1));
            if(bands.floor_limited) metrics+="    ["+tr("ACP near noise floor")+"]";
        }
        const int metricFlags=Qt::AlignLeft|Qt::AlignVCenter|Qt::TextWordWrap;
        const double top=spectrumTop();
        const int floor=scale.noise_floor;
        const int firstTick=floor/10*10;
        const int tickCount=(-50-firstTick)/10+1;
        const int labelHeight=p.fontMetrics().height()+2;
        const auto waterfallLabel=[&](int db){
            return calibration ? locale().toString(db+offset,'g',6) : QString::number(db);
        };
        const int labelWidth=std::max({p.fontMetrics().horizontalAdvance("−300"),
                                       p.fontMetrics().horizontalAdvance(waterfallLabel(firstTick)),
                                       p.fontMetrics().horizontalAdvance(waterfallLabel(-50))})+6;
        const double tickSpacing=std::max(1.,(waterfallPanel.width()-41-xTickHalfWidth)*10/(-50-floor));
        const int labelRows=std::min(tickCount,int(std::ceil(labelWidth/tickSpacing)));
        const int metricsWidth=std::max(1,int(spectrumPanel.width())-16);
        const int footer=std::max(18+(labelRows+1)*labelHeight,
            p.fontMetrics().boundingRect(QRect(0,0,metricsWidth,1000),metricFlags,metrics).height()+8);
        const auto spectrumLabel=[&](double db){
            const double level=db+offset;
            return std::abs(level)<1000 ? locale().toString(level,'f',1) : locale().toString(level,'g',6);
        };
        const QStringList spectrumLabels={spectrumLabel(top),spectrumLabel((top+floor)/2),
                                           calibration ? spectrumLabel(floor) : QString::number(floor)};
        int spectrumLabelWidth=38;
        if(calibration)
            for(const auto& label:spectrumLabels)
                spectrumLabelWidth=std::max(spectrumLabelWidth,p.fontMetrics().horizontalAdvance(label));
        auto a=axes(p,spectrumPanel,tr("Channel spectrum · %1").arg(densityUnit),
                    tr("Channel offset (kHz)"),freq,spectrumLabels,footer,spectrumLabelWidth);
        p.drawText(QRectF(spectrumPanel.left()+8,spectrumPanel.bottom()-footer,metricsWidth,footer),metricFlags,metrics);
        const double historySeconds=(dmr::Spectrum::history-1)*scale.spectrum.bins/double(dmr::Spectrum::rate);
        QStringList ages;
        for(double seconds:{0.,historySeconds/2,historySeconds})
            ages<<locale().toString(std::round(seconds*10)/10)+" s";
        auto b=axes(p,waterfallPanel,tr("Waterfall"),tr("Channel offset (kHz)"),freq,ages,footer);
        static const QImage legend=[]{
            auto colors=dmr::Spectrum::palette();
            QImage bar(256,1,QImage::Format_RGB32);
            for(int i=0;i<256;++i)bar.setPixel(i,0,qRgb(colors[i][0],colors[i][1],colors[i][2]));
            return bar;
        }();
        QRectF bar(b.left(),b.bottom()+xAxisTitleBottom+2,b.width(),10);
        p.drawImage(bar,legend);
        const auto levelX=[&](double db){
            return bar.left()+bar.width()*std::clamp((db-floor)/(-50-floor),0.,1.);
        };
        p.setPen(ink);
        for(int i=0;i<tickCount;++i){
            const int db=firstTick+10*i;
            const double x=levelX(db);
            p.drawLine(QPointF(x,bar.bottom()),QPointF(x,bar.bottom()+4));
            const double y=bar.bottom()+5+(i%labelRows)*labelHeight;
            const double labelLeft=std::clamp(x-labelWidth/2.,waterfallPanel.left(),
                std::max(waterfallPanel.left(),waterfallPanel.right()-labelWidth));
            p.drawText(QRectF(labelLeft,y,labelWidth,labelHeight),
                       Qt::AlignCenter,waterfallLabel(db));
        }
        QRectF populated(b.left(),b.top(),b.width(),b.height()*water.height()/dmr::Spectrum::history);
        auto level=hoverLevel(populated);
        QString readout=densityUnit;
        if(level){
            double x=levelX(*level);
            p.setPen(QPen(Qt::black,3));p.drawLine(QPointF(x,bar.top()-1),QPointF(x,bar.bottom()+1));
            p.setPen(QPen(Qt::white,1));p.drawLine(QPointF(x,bar.top()-1),QPointF(x,bar.bottom()+1));
            readout=spectrumLabel(*level)+" "+densityUnit;
        }
        p.setPen(ink);
        p.drawText(QRectF(bar.left(),bar.bottom()+5+labelRows*labelHeight,
                          bar.width(),labelHeight),Qt::AlignCenter,readout);
        QStringList timeTicks;
        for(double ms:{0.,.104,.208,.313,.417}) timeTicks << locale().toString(ms);
        auto c=axes(p,eyePanel,tr("4FSK eye diagram · Hz"),tr("Time (ms)"),timeTicks,{QString::number(scale.deviation_hz),"0",QString::number(-scale.deviation_hz)},20);
        if(cursorPoint && !c.isEmpty() && c.contains(*cursorPoint)){
            const double fraction=(cursorPoint->y()-c.top())/c.height();
            const int hz=int(std::lround((1-2*fraction)*scale.deviation_hz));
            p.drawText(QRectF(c.left(),c.bottom()+xAxisTitleBottom,c.width(),19),Qt::AlignCenter,
                       locale().toString(hz)+" Hz");
        }
        unsigned peak=scale.histogram_max;
        auto d=axes(p,histogramPanel,tr("Decision levels · Count"),tr("Frequency deviation (kHz)"),{locale().toString(-scale.deviation_hz/1000.),"0",locale().toString(scale.deviation_hz/1000.)},{QString::number(peak),"0"},20);
        if(cursorPoint && !d.isEmpty() && d.contains(*cursorPoint)){
            const double fraction=(cursorPoint->x()-d.left())/d.width();
            const int hz=int(std::lround((2*fraction-1)*scale.deviation_hz));
            p.drawText(QRectF(d.left(),d.bottom()+xAxisTitleBottom,d.width(),19),Qt::AlignCenter,
                       locale().toString(hz)+" Hz");
        }
        if(!frame)return;
        p.fillRect(b,QColor(9,16,30));
        if(!water.isNull())p.drawImage(populated,water);
        if(!eye.isNull()){
            p.drawImage(c,eye);p.setPen(QPen(grid,1,Qt::DashLine));
            for(double pos:{.25,.75})p.drawLine(QPointF(c.x()+pos*c.width(),c.top()),QPointF(c.x()+pos*c.width(),c.bottom()));
        }
        if(frame->has_spectrum){
            QPainterPath path;bool first=true;
            const int bins=int(frame->spectrum.size());
            for(int i=0;i<bins;++i){
                double f=dmr::Spectrum::frequency(i,bins);
                if(std::abs(f)>12500)continue;
                QPointF pos(a.x()+a.width()*(f+12500)/25000,a.bottom()-a.height()*(frame->spectrum[i]-floor)/(top-floor));
                if(first){path.moveTo(pos);first=false;}else path.lineTo(pos);
            }
            p.save();p.setClipRect(a);p.setPen(trace);p.drawPath(path);p.restore();
        }
        for(int i=0;i<160;++i){
            double height=d.height()*std::min(peak,frame->histogram[i])/peak;
            p.fillRect(QRectF(d.left()+i*d.width()/160,d.bottom()-height,d.width()/160+.25,height),trace);
        }
        const auto& tones=frame->modulation.tones;
        if(!tones) return;
        const double halfRange=scale.deviation_hz;
        for(size_t i=0;i<tones->hz.size();++i){
            const double hz=tones->hz[i]-frame->plot_center_hz;
            if(std::abs(hz)>halfRange) continue;
            const double fraction=(hz+halfRange)/(2*halfRange);
            const bool inner=i==1 || i==2;
            p.setPen(QPen(QColor(inner ? "#ffe083" : "#ff9bb7"),1,
                          inner ? Qt::DashLine : Qt::SolidLine));
            const double x=d.left()+fraction*d.width();
            p.drawLine(QPointF(x,d.top()),QPointF(x,d.bottom()));
            if(!eye.isNull()){
                const double y=c.bottom()-fraction*c.height();
                p.drawLine(QPointF(c.left(),y),QPointF(c.right(),y));
            }
        }
    }
};
