#include "Display.h"
#include "HeaderStatus.h"
#include "BavPixel.h"
#include "MonoFont.h"
#include "BootLogoBitmap.h"
#include "Settings.h"
#include "Battery.h"
#include "Theme.h"
#include "MarqueeMotion.h"
#include <pgmspace.h>
#include <SD.h>
Display display;
Display::Display():tft(Config::PIN_TFT_CS,Config::PIN_TFT_DC,Config::PIN_TFT_RST){}
void Display::begin(){
  tft.initR(INITR_BLACKTAB);tft.setRotation(Config::TFT_ROTATION);tft.setSPISpeed(Config::SPI_TFT_HZ);
  palette(settings.data.themePreset);clear();
#if MONOPOD_BOARD == MONOPOD_BOARD_ESP32_S3
  buffer=new GFXcanvas16(160,128);
  if(!buffer || !buffer->getBuffer()){
    if(buffer){delete buffer;buffer=nullptr;}
    MONOPOD_LOG.println("TFT: framebuffer unavailable; using direct drawing");
  }else MONOPOD_LOG.println("TFT: 160x128 framebuffer enabled");
#endif
}
bool Display::reloadTheme(){
  if(loadPalette(settings.data.themePreset))return true;
  theme.unload();palette(ThemePresets::Default);return false;
}
bool Display::selectTheme(uint8_t preset){
  if(!loadPalette(preset))return false;
  settings.data.themePreset=preset;
  settings.markDirty();
  return true;
}
bool Display::loadPalette(uint8_t preset){
  if(preset==ThemePresets::Custom){if(!theme.reload())return false;}
  else if(preset==ThemePresets::ClassicDark){if(!theme.loadClassicDark())return false;}
  else if(preset<=ThemePresets::ClassicLight)theme.unload();
  else return false;
  palette(preset);
  return true;
}
void Display::palette(uint8_t preset){
  themePreset_=preset;
  bg=themed(0,0xffff);fg=themed(1,0);hi=themed(2,0);low=themed(3,0);
}
uint16_t Display::themed(uint8_t i,uint16_t fallback)const{
  if(i>=12)return fallback;
  if(theme.active())return theme.color(i);
  return ThemePresets::colors[themePreset_<=ThemePresets::ClassicLight?themePreset_:ThemePresets::Default][i];
}
void Display::sleepPanel(){
  if(panelAsleep)return;
  tft.enableSleep(true);
  panelSleptAt=millis();
  panelAsleep=true;
}
void Display::wakePanel(){
  if(!panelAsleep)return;
  // ST7735S requires time between sleep commands and before drawing after SLPOUT.
  constexpr uint32_t settleMs=120;
  const uint32_t asleepFor=millis()-panelSleptAt;
  if(asleepFor<settleMs)delay(settleMs-asleepFor);
  tft.enableSleep(false);
  delay(settleMs);
  panelAsleep=false;
}
void Display::clear(){surface().fillRect(OX,OY,160,128,bg);}
void Display::startFrame(){inFrame=(buffer && buffer->getBuffer());}
void Display::endFrame(){
  if(!inFrame)return;
  inFrame=false;
  // Dirty sections of Now Playing are updated directly, not via full-frame DMA.
  tft.drawRGBBitmap(OX,OY,buffer->getBuffer(),160,128);
}
static bool utf8next(const String& s,size_t& i,uint32_t& cp){
  if(i>=s.length())return false;
  uint8_t c=(uint8_t)s[i++];if(c<128){cp=c;return true;}
  if((c&0xe0)==0xc0 && i<s.length()){
    cp=((uint32_t)(c&0x1f)<<6)|((uint8_t)s[i++]&0x3f);return true;
  }
  if((c&0xf0)==0xe0 && i+1<s.length()){
    uint8_t c2=(uint8_t)s[i++],c3=(uint8_t)s[i++];
    cp=((uint32_t)(c&0x0f)<<12)|((uint32_t)(c2&0x3f)<<6)|(c3&0x3f);return true;
  }
  cp='?';return true;
}
static bool fontFind(uint32_t cp,bool small,MonoFont::Glyph& out){
  const MonoFont::Glyph* a=small?MonoFont::small:MonoFont::big;
  const size_t n=small?MonoFont::smallCount:MonoFont::bigCount;
  for(size_t i=0;i<n;i++){
    if(pgm_read_word(&a[i].codepoint)==cp){memcpy_P(&out,&a[i],sizeof(out));return true;}
  }
  return false;
}
static uint16_t blend565(uint16_t a,uint16_t b,uint8_t opacity){
  const int inv=15-opacity;
  uint16_t r=((((a>>11)&31)*inv+((b>>11)&31)*opacity+7)/15);
  uint16_t g=((((a>>5)&63)*inv+((b>>5)&63)*opacity+7)/15);
  uint16_t bl=(((a&31)*inv+(b&31)*opacity+7)/15);
  return (r<<11)|(g<<5)|bl;
}
void Display::drawGlyph(int x,int y,uint32_t cp,uint16_t front,uint16_t back,bool small,int clipLeft,int clipRight){
  ThemeManager::Glyph cg;
  if(theme.active() && (theme.glyph(cp,small,cg)||theme.glyph('?',small,cg))){
    const int height=small?12:16;
    for(int yy=0;yy<height;yy++){
      const int dy=y+yy;if(dy<0||dy>=128)continue;
      for(int xx=0;xx<cg.advance;xx++){
        const int dx=x+xx;if(dx<clipLeft||dx>=clipRight||dx<0||dx>=160)continue;
        uint8_t alpha= xx<cg.width?theme.alpha(cg,small,xx,yy):0;
        if(!settings.data.fontSmoothing)alpha=(alpha>=8)?15:0;
        surface().writePixel(OX+dx,OY+dy,alpha==15?front:alpha==0?back:blend565(back,front,alpha));
      }
    }
    return;
  }
  MonoFont::Glyph g; if(!fontFind(cp,small,g))fontFind('?',small,g);
  const int height=small?12:16;
  for(int yy=0;yy<height;yy++){
    const int dy=y+yy;if(dy<0||dy>=128)continue;
    for(int xx=0;xx<g.advance;xx++){
      const int dx=x+xx;
      if(dx<clipLeft||dx>=clipRight||dx<0||dx>=160)continue;
      uint8_t alpha=MonoFont::alpha(g,small,xx,yy);
      if(!settings.data.fontSmoothing)alpha=(alpha>=8)?15:0;
      surface().writePixel(OX+dx,OY+dy,
        alpha==15?front:(alpha==0?back:blend565(back,front,alpha)));
    }
  }
}
static int glyphAdvance(uint32_t cp,bool small){
  ThemeManager::Glyph cg;
  if(theme.active()&&(theme.glyph(cp,small,cg)||theme.glyph('?',small,cg)))return cg.advance;
  MonoFont::Glyph g;if(!fontFind(cp,small,g))fontFind('?',small,g);return g.advance;
}
int Display::textWidth(const String& s,bool small)const{
  size_t i=0;uint32_t cp;int width=0;
  while(utf8next(s,i,cp))width+=glyphAdvance(cp,small);
  return width;
}
void Display::drawString(int x,int y,const String& value,uint16_t f,uint16_t b,bool small,uint8_t maxChars,int maxX){
  size_t i=0;uint32_t cp;uint8_t count=0;
  surface().startWrite();
  while(utf8next(value,i,cp) && (!maxChars || count<maxChars)){
    const int advance=glyphAdvance(cp,small);
    if(x+advance>maxX)break;
    drawGlyph(x,y,cp,f,b,small);x+=advance;count++;
  }
  surface().endWrite();
}
void Display::text(int x,int y,const String& s,uint16_t f,uint16_t b,uint8_t limit){drawString(x,y,s,f,b,false,limit);}
void Display::smallText(int x,int y,const String& s,uint16_t f,uint16_t b,uint8_t limit){drawString(x,y,s,f,b,true,limit);}
void Display::serialText(int x,int y,const String& serial,uint16_t front,uint16_t back){
  // Built-in 5x7 font has an exact 6px advance, compared to 8-10px for
  // the regular 12px small font. A 16-char GUID takes 96px, so there is no
  // cropping or scrolling and both S/N and the entire value fit on one row.
  // The 2px y-offset visually aligns this 8px face with the 12px label.
  surface().setTextSize(1);
  surface().setTextWrap(false);
  surface().setTextColor(front,back);
  surface().setCursor(OX+x,OY+y+2);
  surface().print(serial);
}
void Display::centerText(int y,const String& s,bool small,bool inv){
  const int w=textWidth(s,small);int x=max(2,(160-w)/2);
  drawString(x,y,s,inv?bg:fg,inv?hi:bg,small,0);
}
void Display::statusIcons(bool held,bool playbackActive,uint8_t wifiBars,bool nowPlaying,bool playbackPaused){
  const auto layout=HeaderStatus::layout(held,playbackActive,playbackPaused,wifiBars,nowPlaying);
  const auto statusColor=themed(9,fg);
  const auto playColor=themed(7,fg);
  // Redraw both slots so a moved HOLD icon never leaves pixels behind.
  surface().fillRect(OX,OY,HeaderStatus::kTitleLeft,19,bg);
  switch(layout.primary){
    case HeaderStatus::Primary::Wifi:
      for(uint8_t i=0;i<wifiBars && i<3;i++){
        const int height=3+3*i;
        surface().fillRect(OX+HeaderStatus::kFirstSlot+5*i,OY+15-height,3,height,statusColor);
      }
      break;
    case HeaderStatus::Primary::Playing:
      surface().fillTriangle(OX+7,OY+4,OX+7,OY+15,OX+17,OY+9,playColor);
      break;
    case HeaderStatus::Primary::Paused:
      surface().fillRect(OX+7,OY+4,3,11,playColor);
      surface().fillRect(OX+14,OY+4,3,11,playColor);
      break;
    case HeaderStatus::Primary::None:
      break;
  }
  if(layout.holdX>=0){
    // Use a fixed-size H so a theme font cannot spill into the title.
    const int x=OX+layout.holdX;
    surface().fillRect(x,OY+4,2,11,statusColor);
    surface().fillRect(x+HeaderStatus::kHoldWidth-2,OY+4,2,11,statusColor);
    surface().fillRect(x+2,OY+8,HeaderStatus::kHoldWidth-4,2,statusColor);
  }
}
String Display::fittedTitle(const String& title, int width,bool small) const {
  if(textWidth(title,small)<=width)return title;
  const String dots="...";
  const int dotsWidth=textWidth(dots,small);
  String result;
  // Iterate by UTF-8 codepoint, never cut a multibyte glyph in half.
  size_t i=0;uint32_t cp=0;
  while(i<title.length()){
    size_t before=i;
    if(!utf8next(title,i,cp))break;
    const String prefix=title.substring(0,i);
    if(textWidth(prefix,small)+dotsWidth>width){i=before;break;}
    result=prefix;
  }
  return result+dots;
}
void Display::header(const String& title,bool held,bool playbackActive,uint8_t wifiBars,bool nowPlaying,bool playbackPaused){
  surface().fillRect(OX,OY,160,20,bg);
  statusIcons(held,playbackActive,wifiBars,nowPlaying,playbackPaused);
  headerTitleMarquee(title,0);
  batteryIcon();
  surface().drawFastHLine(OX,OY+19,160,themed(11,fg));
}
void Display::footer(const String& s){
  if(s.isEmpty())return;
  surface().drawFastHLine(OX,OY+114,160,themed(11,fg));
  surface().fillRect(OX,OY+115,160,13,bg);
  smallText(5,115,s,fg,bg);
}
// A pixel-clipped marquee: no glyph can overlap a neighboring row or icon.
// Repeated text begins arriving from the right before the previous copy exits.
void Display::windowText(int left,int y,int width,const String& value,bool small,int offset,uint16_t front,uint16_t back){
  if(width<=0 || left<0 || left+width>160)return;
  const int h=small?12:16;
  surface().fillRect(OX+left,OY+y,width,h,back);
  const int wordWidth=textWidth(value,small);
  if(wordWidth<=0)return;
  if(wordWidth<=width){
    surface().startWrite();
    int x=left+(width-wordWidth)/2;
    size_t i=0;uint32_t cp;
    while(utf8next(value,i,cp)){
      drawGlyph(x,y,cp,front,back,small,left,left+width);x+=glyphAdvance(cp,small);
    }
    surface().endWrite();
    return;
  }
  const int period=wordWidth+MarqueeMotion::kGapPixels;
  int pos=MarqueeMotion::phase((uint32_t)offset,wordWidth);
  if(pos<0)pos+=period;
  // Skip off-window glyphs without allocating clipped temporary strings.
  surface().startWrite();
  for(int copy=0;copy<2;copy++){
    int x=left-pos+copy*period;
    size_t i=0;uint32_t cp;
    while(utf8next(value,i,cp)){
      const int advance=glyphAdvance(cp,small);
      if(x<left+width && x+advance>left)
        drawGlyph(x,y,cp,front,back,small,left,left+width);
      x+=advance;
      if(x>=left+width)break;
    }
  }
  surface().endWrite();
}
void Display::headerTitleMarquee(const String& label,int scrollPx){
  constexpr int left=HeaderStatus::kTitleLeft,width=100;
  const bool small=textWidth(label,false)>width;
  // Clear the title rectangle only. The left control icon and battery persist.
  surface().fillRect(OX+left,OY+2,width,17,bg);
  windowText(left,small?4:3,width,label,small,scrollPx,themed(8,fg),bg);
}
void Display::listRow(uint8_t row,const String& s,bool selected,bool submenu,int scrollPx){
  if(row>=ROW_COUNT)return;
  int y=21+row*18;
  uint16_t back=selected?hi:bg,front=selected?themed(4,bg):fg;
  surface().fillRect(OX+2,OY+y,156,18,back);
  const int maxWidth=submenu?137:149;
  if(selected && textWidth(s)>maxWidth)
    windowText(6,y+1,maxWidth,s,false,scrollPx,front,back);
  else
    text(6,y+1,textWidth(s)>maxWidth?fittedTitle(s,maxWidth):s,front,back);
  if(submenu){surface().fillTriangle(OX+150,OY+y+6,OX+155,OY+y+9,OX+150,OY+y+12,themed(selected?6:5,front));}
}
void Display::progress(int x,int y,int w,int percent){
  percent=constrain(percent,0,100);
  surface().drawRect(OX+x,OY+y,w,8,themed(11,fg));
  surface().fillRect(OX+x+2,OY+y+2,w-4,4,bg);
  if(percent) surface().fillRect(OX+x+2,OY+y+2,(w-4)*percent/100,4,themed(10,fg));
}
void Display::syncScreen(bool wifi,bool transferring,const String& address,const String& otaLine,bool otaUpdating){
  clear();
  // Minimal 160x128 monochrome-like lock screen. No status bar/navigation.
  const int cx=80;
  if(wifi){
    // Three circular Wi-Fi arcs (show upper half only), plus center dot.
    for(int r=23;r>=9;r-=7)surface().drawCircle(OX+cx,OY+37,r,themed(5,fg));
    surface().fillRect(OX+51,OY+38,58,30,bg);
    surface().fillCircle(OX+cx,OY+38,3,themed(5,fg));
  }else{
    // USB trident icon: stem, square/circle/triangle tips.
    surface().drawLine(OX+cx,OY+41,OX+cx,OY+13,themed(5,fg));
    surface().drawLine(OX+cx,OY+24,OX+65,OY+24,themed(5,fg));
    surface().drawLine(OX+65,OY+24,OX+65,OY+17,themed(5,fg));
    surface().fillRect(OX+62,OY+12,7,7,themed(5,fg));
    surface().drawLine(OX+cx,OY+32,OX+95,OY+32,themed(5,fg));
    surface().drawLine(OX+95,OY+32,OX+95,OY+23,themed(5,fg));
    surface().fillCircle(OX+95,OY+22,4,themed(5,fg));
    surface().fillTriangle(OX+cx,OY+5,OX+cx-5,OY+14,OX+cx+5,OY+14,themed(5,fg));
    surface().fillCircle(OX+cx,OY+41,3,themed(5,fg));
  }
  // Adafruit 5x7 bitmap scaled to ~18x24. Duplicate by 1px for boldness.
  surface().setTextSize(3);surface().setTextColor(themed(7,fg));
  surface().setCursor(OX+44,OY+49);surface().print("SYNC");
  surface().setCursor(OX+45,OY+49);surface().print("SYNC");
  surface().setTextSize(1);
  const uint16_t color=fg,back=bg;
  smallText(3,77,otaUpdating?otaLine:(transferring?"DATA TRANSFER ACTIVE":(wifi?otaLine:"USB sync active")),color,back);
  if(wifi && !address.isEmpty())smallText(3,91,"IP: "+address,color,back);
  smallText(3,101,otaUpdating?"DO NOT POWER OFF":"DO NOT REMOVE SD",color,back);
  smallText(3,113,wifi?"KEEP Wi-Fi CONNECTED":"DO NOT UNPLUG USB",color,back);
}
void Display::clock(const String& dt){centerText(47,dt,true);}
static String timeLabel(uint32_t seconds){
  return String(seconds/60)+":"+(seconds%60<10?"0":"")+String(seconds%60);
}
uint8_t Display::batteryBand()const {
  if(battery.charging())return 5; // separate band: charging indicator overrides charge level
  int pct=battery.level();
  if(pct<0)return 255;
  if(pct>=75)return 4;
  if(pct>=50)return 3;
  if(pct>=25)return 2;
  if(pct>0)return 1;
  return 0;
}
void Display::batteryIcon(){
  const int bx=136,by=6;
  surface().fillRect(OX+bx,OY+by,22,10,bg);
  surface().drawRect(OX+bx,OY+by,19,9,themed(9,fg));
  surface().fillRect(OX+bx+19,OY+by+3,2,3,themed(9,fg));
  int b=batteryBand();
  if(b==5){ // charging: filled battery with contrasting lightning bolt
    surface().fillRect(OX+bx+2,OY+by+2,15,5,themed(9,fg));
    surface().drawLine(OX+bx+10,OY+by+2,OX+bx+8,OY+by+4,bg);
    surface().drawLine(OX+bx+8,OY+by+4,OX+bx+12,OY+by+4,bg);
    surface().drawLine(OX+bx+12,OY+by+4,OX+bx+10,OY+by+6,bg);
  }else if(b==255){
    surface().fillRect(OX+bx+8,OY+by+2,2,3,themed(9,fg));
    surface().drawPixel(OX+bx+8,OY+by+6,themed(9,fg));
  }else if(b){
    surface().fillRect(OX+bx+2,OY+by+2,(15*b)/4,5,themed(9,fg));
  }
}
void Display::nowPlaying(const String& title,const String& artist,const String& album,bool paused,uint32_t trackNumber,uint32_t trackCount){
  surface().fillRect(OX,OY+20,160,108,bg);
  smallText(7,21,String(trackNumber)+" of "+String(trackCount),fg,bg);
  // The smaller font leaves more room for long track details.
  nowPlayingTitleMarquee(title,0);
  centerText(56,fittedTitle(artist,152,true),true);
  centerText(74,fittedTitle(album,152,true),true);
  (void)paused;
}
void Display::nowPlayingTitleMarquee(const String& title,int scrollPx){
  windowText(4,38,152,title,true,scrollPx,fg,bg);
}
void Display::nowPlayingControls(uint8_t mode,uint8_t progress,uint8_t volume,uint32_t elapsed,uint32_t duration,uint32_t seekSeconds){
  // Update only the bottom region; never erase the header and metadata lines.
  constexpr int barY=96,barHeight=10;
  constexpr int trackX=13,trackWidth=134;
  surface().fillRect(OX,OY+barY,160,32,bg);
  auto slider=[&](int x,int width,int amount,uint16_t color){
    surface().drawRoundRect(OX+x,OY+barY,width,barHeight,5,themed(11,fg));
    const int fill=(width-4)*constrain(amount,0,100)/100;
    if(fill>0)surface().fillRoundRect(OX+x+2,OY+barY+2,fill,6,min(3,fill/2),color);
  };
  if(mode==1){
    slider(21,118,volume,themed(7,fg));
    // A small speaker at minimum, with sound-wave marks at maximum.
    surface().fillRect(OX+4,OY+barY+3,3,4,fg);
    surface().fillTriangle(OX+6,OY+barY+5,OX+12,OY+barY+1,OX+12,OY+barY+8,fg);
    surface().fillRect(OX+142,OY+barY+3,3,4,fg);
    surface().fillTriangle(OX+144,OY+barY+5,OX+150,OY+barY,OX+150,OY+barY+9,fg);
    surface().drawLine(OX+152,OY+barY+2,OX+154,OY+barY+4,fg);
    surface().drawLine(OX+154,OY+barY+5,OX+152,OY+barY+7,fg);
    return;
  }
  uint32_t at=duration?min(elapsed,duration):elapsed;
  if(mode==2){
    at=min(seekSeconds,duration);
    const int left=trackX+5,span=trackWidth-11;
    const int x=left+(duration?(int)((uint64_t)at*span/duration):0);
    surface().drawRoundRect(OX+trackX,OY+barY,trackWidth,barHeight,5,themed(11,fg));
    surface().fillCircle(OX+x,OY+barY+5,4,themed(10,fg));
  }else{
    slider(trackX,trackWidth,progress,themed(10,fg));
  }
  smallText(6,112,timeLabel(at),fg,bg);
  String right=duration?"-"+timeLabel(duration-at):"--:--";
  smallText(154-textWidth(right,true),112,right,fg,bg);
}
void Display::drawBuiltinBootLogo(){
  const BuiltinBootLogo& logo=builtinBootLogos[ThemePresets::bootLogo(themePreset_)];
  tft.fillRect(OX,OY,160,128,logo.background);
  uint16_t row[128],color=0;
  uint8_t left=0;
  const uint8_t* run=logo.runs;
  tft.startWrite();
  tft.setAddrWindow(OX+16,OY,128,128);
  for(uint16_t y=0;y<128;++y){
    for(uint16_t x=0;x<128;++x){
      if(!left){left=pgm_read_byte(run++);color=pgm_read_word(logo.colors+pgm_read_byte(run++));}
      row[x]=color;
      --left;
    }
    tft.writePixels(row,128);
  }
  tft.endWrite();
}

bool Display::drawBootFrame(uint16_t index){
  auto* pixels=buffer?buffer->getBuffer():nullptr;
  const bool temporary=!pixels;
  if(temporary)pixels=(uint16_t*)malloc(BootLogoAsset::PixelBytes);
  const bool ok=bootAsset.frame(index,pixels);
  if(ok)tft.drawRGBBitmap(OX,OY,pixels,BootLogoAsset::Width,BootLogoAsset::Height);
  if(temporary)free(pixels);
  return ok;
}

bool Display::bootLogoTick(){
  if(bootAsset.frameCount()<2)return false;
  const uint32_t elapsed=millis()-bootStarted;
  uint16_t next=bootFrame;
  while(next+1<bootAsset.frameCount()&&elapsed>=bootAsset.endTime(next))++next;
  if(next!=bootFrame){
    if(!drawBootFrame(next)){bootAsset.close();return false;}
    bootFrame=next;
  }
  if(bootFrame+1==bootAsset.frameCount()){bootAsset.close();return false;}
  return true;
}

void Display::bootLogo(bool hasCard){
  if(hasCard && bootAsset.open(BootLogoAsset::Path)){
    if(drawBootFrame(0)){
      bootFrame=0;
      bootStarted=millis();
      if(bootAsset.frameCount()==1)bootAsset.close();
      return;
    }
    bootAsset.close();
  }
  if(!hasCard){drawBuiltinBootLogo();return;}
  // Older cards can still use the original raw RGB565 file.
  tft.fillRect(OX,OY,160,128,0x0000);
  File f=SD.open("/MonoPod/boot.rgb565",FILE_READ);
  if(f && (f.size()==160UL*128UL*2UL || f.size()==128UL*128UL*2UL)){
    const int logoWidth=f.size()==128UL*128UL*2UL?128:160;
    const int x=OX+(160-logoWidth)/2;
    uint16_t line[160];
    bool complete=true;
    for(int y=0;y<128;y++){
      if(f.read((uint8_t*)line,(size_t)logoWidth*2)!=(int)(logoWidth*2)){
        complete=false;break;
      }
      tft.drawRGBBitmap(x,OY+y,line,logoWidth,1);
    }
    f.close();
    if(complete)return;
    tft.fillRect(OX,OY,160,128,0x0000); // partial asset: fall back to builtin
  }
  if(f)f.close();
  drawBuiltinBootLogo();
}
bool Display::streamMonoFrame(const uint8_t* bits,uint16_t white,uint16_t black){
  if(!bits)return false;
  uint16_t row[160];
  tft.startWrite();tft.setAddrWindow(OX,OY,160,128);
  for(int y=0;y<128;y++){
    for(int x=0;x<160;x++){
      int i=y*160+x;row[x]=(bits[i>>3]&(0x80>>(i&7)))?white:black;
    }
    tft.writePixels(row,160);
  }
  tft.endWrite();return true;
}

bool Display::streamGray2Frame(const uint8_t* bits,const uint16_t colors[4]){
  if(!bits)return false;
  uint16_t row[160];
  tft.startWrite();tft.setAddrWindow(OX,OY,160,128);
  for(int y=0;y<128;y++){
    for(int x=0;x<160;x++){
      const int i=y*160+x;
      const uint8_t v=(bits[i>>2]>>(6-2*(i&3)))&3;
      row[x]=colors[v];
    }
    tft.writePixels(row,160);
  }
  tft.endWrite();return true;
}

// One SPI transaction per complete frame, line conversion without a 40KB stack array.
bool Display::streamGray6Frame(const uint8_t* bits){
  if(!bits)return false;
  uint16_t row[160];
  tft.startWrite();tft.setAddrWindow(OX,OY,160,128);
  for(int y=0;y<128;y++){
    for(int x=0;x<160;x++){
      const uint32_t pixel=(uint32_t)y*160u+(uint32_t)x;
      row[x]=BavPixel::gray6To565(BavPixel::gray6(bits,pixel));
    }
    tft.writePixels(row,160);
  }
  tft.endWrite();return true;
}
bool Display::streamRgb565Frame(const uint8_t* bits){
  if(!bits)return false;
  uint16_t row[160];
  tft.startWrite();tft.setAddrWindow(OX,OY,160,128);
  for(int y=0;y<128;y++){
    const uint8_t* src=bits+(uint32_t)y*160u*2u;
    for(int x=0;x<160;x++)row[x]=BavPixel::rgb565(src,(size_t)x);
    tft.writePixels(row,160);
  }
  tft.endWrite();return true;
}
