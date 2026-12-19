/*
 * HippoPlayer for Linux
 * Copyright (C) 2026 HippoPlayer contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Portions adapted from HippoPlayer by Kari-Pekka Koljonen remain under
 * the MIT notice in assets/LICENSE.md.
 */
#define main hipmain
#include "main.cpp"
#undef main
#define QT_WIDGETS_LIB
#define QT_GUI_LIB
#include <QtTest/QTest>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QThread>
#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QFileSystemModel>
#include <QItemSelectionModel>
#include <QPushButton>

// A folder highlighted in the open dialog must be accepted directly (rather
// than entered) and expand recursively through the normal import path.
static bool checkFolderDialog(Hippo &hip, const QString &track) {
    QTemporaryDir temp;
    QDir root(temp.path());
    if (!temp.isValid() || !root.mkdir("Album") || !root.mkdir("Album/Disc 2"))
        return false;
    if (!QFile::copy(track, root.filePath("Album/z.mp3")) ||
        !QFile::copy(track, root.filePath("Album/Disc 2/a.mp3")))
        return false;
    const auto folder = root.filePath("Album");
    HippoOpenDialog dialog(&hip, "Add music", temp.path());
    dialog.show();
    QAbstractItemView *view = nullptr;
    QModelIndex target;
    const bool found = QTest::qWaitFor([&] {
        if (!view) {
            view = dialog.findChild<QAbstractItemView *>("treeView");
            if (!view || !view->isVisible())
                view = dialog.findChild<QAbstractItemView *>("listView");
        }
        if (!view || !view->model())
            return false;
        const auto *model = view->model();
        for (int row = 0; row < model->rowCount(view->rootIndex()); ++row) {
            const auto index = model->index(row, 0, view->rootIndex());
            if (index.data(QFileSystemModel::FilePathRole).toString() == folder) {
                target = index;
                return true;
            }
        }
        return false;
    }, 4000);
    if (!found)
        return false;
    view->selectionModel()->select(target, QItemSelectionModel::ClearAndSelect |
                                               QItemSelectionModel::Rows);
    view->selectionModel()->setCurrentIndex(target, QItemSelectionModel::NoUpdate);
    QTest::qWait(50);
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    if (!buttons || !buttons->button(QDialogButtonBox::Open) ||
        !buttons->button(QDialogButtonBox::Open)->isEnabled())
        return false;
    dialog.accept();
    if (dialog.result() != QDialog::Accepted || dialog.paths() != QStringList{folder})
        return false;
    hip.add(dialog.paths(), true);
    return hip.queue == QStringList{root.filePath("Album/Disc 2/a.mp3"),
                                    root.filePath("Album/z.mp3")};
}

// Cancelling the Open dialog must still remember the folder being viewed.
static bool checkOpenDialogCancel(Hippo &hip) {
    QTemporaryDir temp;
    QDir root(temp.path());
    if (!temp.isValid() || !root.mkdir("Viewed"))
        return false;
    const auto viewed = QDir(root.filePath("Viewed")).absolutePath();
    const auto previous = hip.directory;
    hip.directory = temp.path();
    QTimer closer;
    closer.setInterval(20);
    int attempts = 0;
    QObject::connect(&closer, &QTimer::timeout, [&] {
        if (auto *dialog = dynamic_cast<HippoOpenDialog *>(QApplication::activeModalWidget())) {
            dialog->setDirectory(viewed);
            dialog->reject();
            closer.stop();
        } else if (++attempts > 200) {
            closer.stop();
        }
    });
    closer.start();
    const auto picked = hip.pickPaths("Test cancel");
    closer.stop();
    const bool remembered = picked.isEmpty() &&
                            hip.settings.value("directory").toString() == viewed;
    hip.directory = previous;
    return remembered;
}

// Add in the built-in browser must ignore the "[..]" parent row and scan real
// folders in the background instead of blocking the GUI thread.
static bool checkBrowserAdd(Hippo &hip, const QString &track) {
    QTemporaryDir temp;
    QDir root(temp.path());
    if (!temp.isValid() || !root.mkdir("Album") || !root.mkdir("Album/Disc 2"))
        return false;
    if (!QFile::copy(track, root.filePath("Album/z.mp3")) ||
        !QFile::copy(track, root.filePath("Album/Disc 2/a.mp3")))
        return false;
    hip.stop();
    hip.queue.clear();
    hip.directory = root.filePath("Album");
    hip.setView(2);
    if (hip.browser.size() != 3)
        return false;
    hip.select(0); // "[..]" parent: Add must not import the parent tree.
    hip.action(11);
    QTest::qWait(100);
    if (!hip.queue.isEmpty())
        return false;
    hip.select(1); // "Disc 2": Add scans it in the background.
    hip.action(11);
    const bool added = QTest::qWaitFor(
        [&] { return hip.queue == QStringList{root.filePath("Album/Disc 2/a.mp3")}; }, 4000);
    hip.stop();
    hip.queue.clear();
    return added && hip.scanStatus.isEmpty();
}

static bool checkImports(Hippo &hip, const QString &track) {
    QTemporaryDir temp;
    QDir folder(temp.path());
    if (!temp.isValid() || !folder.mkdir("sub"))
        return false;
    const auto first = folder.filePath("sub/alpha.MP3");
    const auto last = folder.filePath("Bravo.mp3");
    const auto cover = folder.filePath("mod.cover.png");
    const auto fake = folder.filePath("fake.mp4");
    const auto broken = folder.filePath("bad.mod");
    QImage image(32, 32, QImage::Format_RGB32);
    image.fill(Qt::red);
    if (!QFile::copy(track, last) || !QFile::copy(track, first) || !image.save(cover) ||
        !QFile::copy(cover, fake) || !QFile::copy(cover, broken))
        return false;
    hip.add({folder.path()}, true);
    if (hip.queue != QStringList{first, broken, last, fake})
        return false;
    QFile playlist(folder.filePath("order.m3u"));
    if (!playlist.open(QFile::WriteOnly))
        return false;
    playlist.write("Bravo.mp3\nmod.cover.png\nsub/alpha.MP3\n");
    playlist.close();
    hip.add({playlist.fileName(), cover}, true);
    if (hip.queue != QStringList{last, first})
        return false;
    // A saved queue can contain old image entries. A misleading extension
    // can also reach the decoder even after filtering at import time.
    hip.queue = {cover, fake, broken, first};
    hip.mode = 2;
    hip.play();
    if (!QTest::qWaitFor([&]{ return hip.audio.file == first && hip.audio.position > 100; }, 4000))
        return false;
    hip.mode = 1;
    hip.add({fake, broken}, true, true);
    if (!QTest::qWaitFor([&]{ return hip.playing.isEmpty() && !hip.audio.error.isEmpty(); }, 4000))
        return false;

    QStringList album;
    for (int n = 1; n <= 6; ++n) {
        auto file = folder.filePath(QString("Artist - VOL.1 - 0%1 Track.mp3").arg(n));
        if (!QFile::copy(track, file))
            return false;
        album << file;
    }
    hip.add({album[5], album[1], album[0], album[2], album[3], album[4]}, true, true);
    if (hip.queue != album || hip.playing != album.first())
        return false;
    hip.add({last, first, playlist.fileName(), album[5], album[2]});
    return hip.queue == album + QStringList{first, last, last, first, album[2], album[5]};
}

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
 hip.info.positionRestored=true;hip.info.move(140,95);hip.info.saveWindowState();hip.info.move(0,0);hip.info.restoreWindowState();
 if(hip.info.pos()!=QPoint(140,95)){fprintf(stderr,"window position restore failed: %d,%d\n",hip.info.pos().x(),hip.info.pos().y());failures++;}
 // 1-4 must toggle scopes even when an auxiliary window has focus.
 hip.scopes[0].show();QTest::qWait(40);
 bool spectrumWasVisible=hip.scopes[2].isVisible();
 QTest::keyClick(&hip.scopes[0],Qt::Key_3);
 bool toggled=hip.scopes[2].isVisible()!=spectrumWasVisible;
 QTest::keyClick(&hip.scopes[0],Qt::Key_3);
 if(!toggled||hip.scopes[2].isVisible()!=spectrumWasVisible){fprintf(stderr,"scope hotkey from auxiliary window failed\n");failures++;}
 hip.scopes[0].hide();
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
 if(!checkImports(hip, QFileInfo(app.arguments().at(1)).dir().filePath("tone.mp3"))) {
     fprintf(stderr, "Folder ordering or invalid-track handling failed\n");
     return 1;
 }
 if(!checkFolderDialog(hip, QFileInfo(app.arguments().at(1)).dir().filePath("tone.mp3"))) {
     fprintf(stderr, "Selecting a folder in the open dialog failed\n");
     return 1;
 }
 if(!checkBrowserAdd(hip, QFileInfo(app.arguments().at(1)).dir().filePath("tone.mp3"))) {
     fprintf(stderr, "Browser Add folder handling failed\n");
     return 1;
 }
 if(!checkOpenDialogCancel(hip)) {
     fprintf(stderr, "Cancelled Open dialog did not remember viewed folder\n");
     return 1;
 }
 if(!isModule(QFileInfo("song.okta")) || !isModule(QFileInfo("song.okt")) ||
    !isModule(QFileInfo("song.mmd0")) || !isModule(QFileInfo("song.mmd1")) ||
    !isModule(QFileInfo("song.mmd2")) || !isModule(QFileInfo("song.mmd3")) ||
    !Hippo::supported(QFileInfo("song.fur"))) {
     fprintf(stderr, "Module alias detection failed\n");
     failures++;
 }
#ifdef WITH_SID
 if(!Hippo::supported(QFileInfo("tune.rsid"))) {
     fprintf(stderr, "RealSID detection failed\n");
     failures++;
 }
#endif
 hip.stop();hip.queue.clear();hip.mode=0;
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
 // Filename sorting puts the longer test.mod before the two-second tones.
 if(!QTest::qWaitFor([&]{return hip.audio.duration>0;},2000))return 1;
 hip.audio.seek(hip.audio.duration-500);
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
 const auto dmf=qEnvironmentVariable("HIPPO_TEST_DMF");
 if(!dmf.isEmpty()){
  hip.stop();hip.queue.clear();
  QElapsedTimer start;start.start();
  hip.add({dmf},true,true);
  const qint64 startMs=start.elapsed();
  bool played=QTest::qWaitFor([&]{return hip.audio.position>150&&std::any_of(hip.audio.pcm.begin(),hip.audio.pcm.end(),[](auto s){return s!=0;});},10000);
  fprintf(stderr,"DefleMask DMF: started=%lldms played=%d error=%s position=%lld duration=%lld\n",startMs,played,qPrintable(hip.audio.error),hip.audio.position,hip.audio.duration);
  if(!played||hip.audio.duration<5000||hip.audio.file!=dmf)failures++;
  if(played){
   hip.audio.pause();QTest::qWait(180);
   if(!hip.audio.paused||hip.audio.position<50){fprintf(stderr,"DMF pause check failed: paused=%d pos=%lld\n",hip.audio.paused,hip.audio.position);failures++;}
   hip.audio.seek(5000);QTest::qWait(300);
   if(hip.audio.position<4000){fprintf(stderr,"DMF seek check failed: pos=%lld\n",hip.audio.position);failures++;}
   hip.audio.pause();
  }
 }
 const auto ftm=qEnvironmentVariable("HIPPO_TEST_FTM");
 if(!ftm.isEmpty()){
  hip.stop();hip.queue.clear();
  hip.add({ftm},true,true);
  bool played=QTest::qWaitFor([&]{return hip.audio.position>150&&std::any_of(hip.audio.pcm.begin(),hip.audio.pcm.end(),[](auto s){return s!=0;});},10000);
  fprintf(stderr,"FamiTracker FTM: played=%d error=%s position=%lld duration=%lld\n",played,qPrintable(hip.audio.error),hip.audio.position,hip.audio.duration);
  if(!played||hip.audio.duration<500||hip.audio.file!=ftm)failures++;
  hip.stop();
 }
 auto testTracker = [&](const char *envName, const char *label, qint64 minDuration) {
  const auto path=qEnvironmentVariable(envName);
  if(path.isEmpty())return;
  hip.stop();hip.queue.clear();
  hip.add({path},true,true);
  bool played=QTest::qWaitFor([&]{return hip.audio.position>150&&std::any_of(hip.audio.pcm.begin(),hip.audio.pcm.end(),[](auto s){return s!=0;});},10000);
  fprintf(stderr,"%s: played=%d error=%s position=%lld duration=%lld\n",label,played,qPrintable(hip.audio.error),hip.audio.position,hip.audio.duration);
  if(!played||hip.audio.duration<minDuration||hip.audio.file!=path)failures++;
  hip.stop();
 };
 testTracker("HIPPO_TEST_FUR","Furnace FUR",500);
 testTracker("HIPPO_TEST_OKTA","Oktalyzer OKTA",5000);
 testTracker("HIPPO_TEST_MMD","OctaMED MMD",5000);
 const auto rsid=qEnvironmentVariable("HIPPO_TEST_RSID");
 if(!rsid.isEmpty()){
  hip.stop();hip.queue.clear();
  hip.add({rsid},true,true);
  bool played=QTest::qWaitFor([&]{return hip.audio.position>150&&std::any_of(hip.audio.pcm.begin(),hip.audio.pcm.end(),[](auto s){return s!=0;});},10000);
  fprintf(stderr,"RealSID RSID: played=%d error=%s position=%lld\n",played,qPrintable(hip.audio.error),hip.audio.position);
  if(!played||hip.audio.file!=rsid)failures++;
  hip.stop();
 }
 auto testSidMus = [&](const char *envName, const char *label) {
  const auto path=qEnvironmentVariable(envName);
  if(path.isEmpty())return;
  hip.stop();hip.queue.clear();
  hip.add({path},true,true);
  bool played=QTest::qWaitFor([&]{return hip.audio.position>150&&std::any_of(hip.audio.pcm.begin(),hip.audio.pcm.end(),[](auto s){return s!=0;});},10000);
  fprintf(stderr,"%s: played=%d error=%s position=%lld\n",label,played,qPrintable(hip.audio.error),hip.audio.position);
  if(!played||hip.audio.file!=path||!hip.audio.description.startsWith("Commodore 64 / Sidplayer"))failures++;
  hip.stop();
 };
 testSidMus("HIPPO_TEST_MUS","C64 Sidplayer MUS");
 testSidMus("HIPPO_TEST_STEREOMUS","Stereo Sidplayer MUS");
 // The audio thread must keep rendering while the GUI thread is blocked,
 // as happens during a window resize or a heavy repaint.
 {
  hip.stop();hip.queue.clear();
  const auto module=QFileInfo(app.arguments().at(1)).dir().filePath("test.mod");
  hip.add({module},true,true);
  if(!QTest::qWaitFor([&]{return hip.audio.position>100;},2500)){
   fprintf(stderr,"audio thread test did not start\n");failures++;
  }else{
   const qint64 before=hip.audio.renderedPosition();
   QThread::msleep(350);
   const qint64 after=hip.audio.renderedPosition();
   if(after-before<200){
    fprintf(stderr,"audio thread stalled while GUI was blocked: before=%lld after=%lld\n",
            before,after);failures++;
   }
   QTest::qWait(80);
   if(hip.audio.position<200){fprintf(stderr,"audio snapshot did not refresh: %lld\n",hip.audio.position);failures++;}
  }
  hip.stop();
 }
 fprintf(stderr,"Failures: %d\n",failures);
 return failures;
}
