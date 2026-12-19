#define main hipmain
#include "main.cpp"
#undef main
#define QT_WIDGETS_LIB
#define QT_GUI_LIB
#include <QtTest/QTest>
int main(int argc,char**argv){
 QApplication app(argc,argv);
 app.setOrganizationName("HippoSmoke");app.setApplicationName("Smoke");
 Hippo hip;hip.audio.setVolume(0);hip.show();
 QTest::qWait(100);
 hip.grab().save("/tmp/opencode/empty.png");
 int failures=0;
 hip.prefs.show();
 if(!QTest::qWaitFor([&]{return !hip.prefs.gadgets.isEmpty();},1000))return 1;
 QTest::mouseClick(&hip.prefs,Qt::LeftButton,{},QPoint(115,22)*hip.scale);
 if(hip.scale!=1.5||hip.size()!=QSize(396,215)||hip.prefs.scale!=1.5)failures++;
 hip.grab().save("/tmp/opencode/hippo-150.png");
 hip.prefs.grab().save("/tmp/opencode/prefs-150.png");
 hip.prefs.hide();
 // The folded corner extends through the last column of the button's bevel.
 auto rightClick = [&](int x, int y) {
     hip.repaint();
     QTest::mouseClick(&hip, Qt::RightButton, {}, QPoint(x, y)*hip.scale);
 };
 const QSize expanded = hip.size();
 rightClick(256,57);
 if(hip.height()>=expanded.height() || hip.allowResize)failures++;
 rightClick(256,57);
 if(hip.size()!=expanded || !hip.allowResize)failures++;
 QTimer::singleShot(0, []{
     if(auto menu=qobject_cast<QMenu*>(QApplication::activePopupWidget())){
         menu->setActiveAction(menu->actions().at(1));
         QTest::keyClick(menu,Qt::Key_Return);
     }
 });
 rightClick(27,hip.listY()+1);
 if(hip.view!=1)failures++;
 hip.setView(0);
 hip.add(app.arguments().mid(1));
 if(hip.queue.size()<2)return 1;
 QTimer::singleShot(0, []{
     if(auto dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
         dialog->setTextValue("Part two");
         dialog->accept();
     }
 });
 rightClick(218,57);
 if(!hip.divider(hip.queue.at(1)))return 1;
 hip.select(0);hip.play();hip.step(1);
 if(hip.selected!=2)failures++;
 hip.step(-1);
 if(hip.selected!=0)failures++;
 hip.stop();
 hip.select(1);hip.action(12);
 for(int i=0;i<hip.queue.size();++i){
 hip.select(i);hip.play();
 auto &a=hip.audio;
 bool started=QTest::qWaitFor([&]{return a.position>100&&std::any_of(a.pcm.begin(),a.pcm.end(),[](auto s){return s!=0;});},2500);
 qWarning()<<hip.queue[i]<<started<<a.error<<a.position<<a.duration;
 if(!started){failures++;continue;}
 hip.repaint();
 if(hip.selected<hip.top||hip.selected>=hip.top+hip.rows())failures++;
 a.pause();QTest::qWait(120);
 if(!a.paused)failures++;
 a.seek(600);a.pause();
 if(!QTest::qWaitFor([&]{return a.position>750;},1200))failures++;
 if(a.mod){
 for(auto &s:hip.scopes)s.show();
 hip.info.show();hip.prefs.show();QTest::qWait(100);
 hip.grab().save("/tmp/opencode/playing.png");
 hip.scopes[2].grab().save("/tmp/opencode/pattern.png");
 }
 hip.action(8);
 }
 hip.select(0);QTest::keyClick(&hip,Qt::Key_F,Qt::ControlModifier);
 if(hip.favourites.size()!=1)failures++;
 QTest::mouseClick(&hip,Qt::LeftButton,{},QPoint(100,45)*hip.scale);
 if(!QTest::qWaitFor([&]{return hip.audio.file==hip.queue[1];},4500))failures++;
 hip.stop();
 bool done=false;
 hip.catalogue.search("4-Mat 1978",[&](QStringList hits){hip.results=hits;done=true;});
 if(!QTest::qWaitFor([&]{return done;},30000)||hip.results.isEmpty())failures++;
 else{
 hip.setView(3);hip.play();
 if(!QTest::qWaitFor([&]{return hip.audio.mod&&hip.audio.position>200;},10000))failures++;
 }
 qWarning()<<hip.catalogue.status<<hip.download.status<<hip.audio.error;
 qWarning()<<"Failures:"<<failures;
 return failures;
}
