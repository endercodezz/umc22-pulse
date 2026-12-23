 // Included in Driver. Keep the dialog's native button types for radio groups,
 // keyboard navigation, accessibility and BM_GETCHECK / BM_SETCHECK.
 static constexpr COLORREF panelBg=RGB(37,37,37),panelText=RGB(220,220,220);
 static constexpr COLORREF panelAccent=RGB(128,173,201);

 static void panelCaption(HWND h){
  // Use the system caption and its standard hit testing. Older versions of
  // Windows simply ignore the unsupported window attributes.
  HMODULE dwm=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
  if(!dwm)return;
  auto setAttribute=(decltype(&DwmSetWindowAttribute))GetProcAddress(dwm,"DwmSetWindowAttribute");
  if(setAttribute){
   BOOL dark=TRUE;
   DWM_WINDOW_CORNER_PREFERENCE corners=DWMWCP_ROUNDSMALL;
   setAttribute(h,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof dark);
   setAttribute(h,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof corners);
  }
  FreeLibrary(dwm);
 }
 static HBRUSH panelBrush(HDC dc,COLORREF color){
  SetDCBrushColor(dc,color);
  return (HBRUSH)GetStockObject(DC_BRUSH);
 }
 static void drawPanelButton(HWND h,HDC dc){
  int saved=SaveDC(dc);
  RECT r;GetClientRect(h,&r);
  int id=GetDlgCtrlID(h);
  bool check=id==IDC_INPUTS;
  LRESULT state=SendMessageW(h,BM_GETSTATE,0,0);
  bool selected=state&BST_CHECKED,pressed=state&BST_PUSHED;
  bool focus=(state&BST_FOCUS)&&!(SendMessageW(h,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
  wchar_t text[64];GetWindowTextW(h,text,64);
  SelectObject(dc,(HFONT)SendMessageW(h,WM_GETFONT,0,0));
  SetBkMode(dc,TRANSPARENT);
  SetTextColor(dc,selected&&!check?RGB(235,245,251):panelText);
  COLORREF edge=selected?panelAccent:RGB(87,87,87);
  COLORREF face=pressed?RGB(42,64,78):selected?RGB(52,80,98):RGB(51,51,51);
  if(check){
   FillRect(dc,&r,panelBrush(dc,panelBg));
   int side=MulDiv(r.bottom,7,10),y=(r.bottom-side)/2;
   RECT box{0,y,side,y+side};
   FillRect(dc,&box,panelBrush(dc,face));
   FrameRect(dc,&box,panelBrush(dc,edge));
   if(selected){
    HPEN pen=CreatePen(PS_SOLID,MulDiv(side,2,13),RGB(215,237,250));
    auto old=SelectObject(dc,pen);
    POINT tick[]={{side/5,y+side/2},{side*2/5,y+side*7/10},{side*4/5,y+side*3/10}};
    Polyline(dc,tick,3);
    SelectObject(dc,old);DeleteObject(pen);
   }
   r.left=side+side/2;
   DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_LEFT|DT_NOPREFIX);
   if(focus){
    SIZE size;GetTextExtentPoint32W(dc,text,lstrlenW(text),&size);
    r.left-=2;r.right=r.left+size.cx+4;
   }
  }else{
   FillRect(dc,&r,panelBrush(dc,face));
   if((GetWindowLongPtrW(h,GWL_STYLE)&BS_TYPEMASK)==BS_DEFPUSHBUTTON)edge=RGB(103,135,154);
   FrameRect(dc,&r,panelBrush(dc,edge));
   DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
   InflateRect(&r,-3,-3);
  }
  if(focus)DrawFocusRect(dc,&r);
  RestoreDC(dc,saved);
 }
 static LRESULT CALLBACK panelButton(HWND h,UINT m,WPARAM w,LPARAM l){
  auto original=(WNDPROC)GetWindowLongPtrW(h,GWLP_USERDATA);
  if(m==WM_ERASEBKGND)return TRUE;
  if(m==WM_PAINT){
   PAINTSTRUCT paint;
   HDC dc=BeginPaint(h,&paint);
   drawPanelButton(h,dc);
   EndPaint(h,&paint);return 0;
  }
  if(m==WM_PRINTCLIENT){drawPanelButton(h,(HDC)w);return 0;}
  LRESULT result=CallWindowProcW(original,h,m,w,l);
  if(m==BM_SETCHECK||m==BM_SETSTATE||m==BM_SETSTYLE||
     m==WM_SETFOCUS||m==WM_KILLFOCUS||m==WM_UPDATEUISTATE)
   InvalidateRect(h,nullptr,FALSE);
  return result;
 }
 static DWORD panelProfile(HWND h){
  DWORD v=IsDlgButtonChecked(h,IDC_INPUTS)?8:0;
  for(int i=IDC_BUFFER_128;i<=IDC_BUFFER_2048;i++)
   if(IsDlgButtonChecked(h,i))return v|(i-IDC_BUFFER_128);
  return v;
 }
 static void panelTextIfChanged(HWND h,int id,const wchar_t* text){
  wchar_t current[160]{};GetDlgItemTextW(h,id,current,160);
  if(wcscmp(current,text))SetDlgItemTextW(h,id,text);
 }
 static bool panelTextFits(HWND label,const wchar_t* text){
  RECT r;GetClientRect(label,&r);
  HDC dc=GetDC(label);
  auto old=SelectObject(dc,(HFONT)SendMessageW(label,WM_GETFONT,0,0));
  SIZE size{};GetTextExtentPoint32W(dc,text,lstrlenW(text),&size);
  SelectObject(dc,old);ReleaseDC(label,dc);
  return size.cx<=r.right;
 }
 void updatePanel(HWND h){
  double rate;getSampleRate(&rate);
  wchar_t s[160];
  if(!configured){
   panelTextIfChanged(h,IDC_STATUS,L"Offline   /   Next session");
   // A selected buffer period is not a measurement of device latency.
   swprintf_s(s,L"Buffer duration   %.2f ms",(128<<(panelProfile(h)&7))*1000.0/rate);
   panelTextIfChanged(h,IDC_LATENCY,s);
   panelTextIfChanged(h,IDC_DETAILS,L"For live changes, use Show ASIO panel in FL Studio.");
   panelTextIfChanged(h,IDC_IO_ERRORS,L"");
   return;
  }
  HRESULT hr=status.load();
  const wchar_t* mode=hr==E_PENDING?L"Starting":FAILED(hr)?L"Error":!thread?L"Stopped":
                      directOut?L"BEHRINGER ASIO":L"WASAPI shared";
  swprintf_s(s,L"%s / %d samples",mode,N);
  panelTextIfChanged(h,IDC_STATUS,s);
  L in,out;getLatencies(&in,&out);
  if(in)swprintf_s(s,L"In %.2f ms    Out %.2f ms",in*1000.0/rate,out*1000.0/rate);
  else swprintf_s(s,L"Out %.2f ms",out*1000.0/rate);
  panelTextIfChanged(h,IDC_LATENCY,s);
  // Large counters can use the space beside Apply without shrinking the font.
  wchar_t io[32];swprintf_s(io,L"I/O errors: %u",errors.load());
  int end=swprintf_s(s,L"Empty: %u  Gaps: %u  Slow blocks: %u",empty.load(),miss.load(),slowBlocks.load());
  wcscat_s(s,L"  ");wcscat_s(s,io);
  bool wrap=!panelTextFits(GetDlgItem(h,IDC_DETAILS),s);
  if(wrap)s[end]=0;
  panelTextIfChanged(h,IDC_DETAILS,s);
  panelTextIfChanged(h,IDC_IO_ERRORS,wrap?io:L"");
 }
 static INT_PTR CALLBACK panel(HWND h,UINT m,WPARAM w,LPARAM l){
  auto d=(Driver*)GetWindowLongPtrW(h,DWLP_USER);
  switch(m){
   case WM_INITDIALOG:{
    SetWindowLongPtrW(h,DWLP_USER,l);
    panelCaption(h);
    for(int id:{IDC_BUFFER_128,IDC_BUFFER_256,IDC_BUFFER_512,IDC_BUFFER_1024,
                IDC_BUFFER_2048,IDC_INPUTS,IDOK,IDCANCEL}){
     HWND b=GetDlgItem(h,id);
     auto original=SetWindowLongPtrW(b,GWLP_WNDPROC,(LONG_PTR)panelButton);
     SetWindowLongPtrW(b,GWLP_USERDATA,original);
    }
    DWORD v=config();
    CheckRadioButton(h,IDC_BUFFER_128,IDC_BUFFER_2048,IDC_BUFFER_128+(v&7));
    CheckDlgButton(h,IDC_INPUTS,(v&8)?BST_CHECKED:BST_UNCHECKED);
    ((Driver*)l)->updatePanel(h);
    SetTimer(h,1,250,nullptr);return TRUE;
   }
   case WM_CTLCOLORDLG:
   case WM_CTLCOLORSTATIC:{
    HDC dc=(HDC)w;
    int id=GetDlgCtrlID((HWND)l);
    bool secondary=id==IDC_DETAILS||id==IDC_IO_ERRORS||(id>=IDC_RATE_LABEL&&id<=IDC_LOOKAHEAD_LABEL);
    SetTextColor(dc,secondary?RGB(187,187,187):panelText);
    SetBkColor(dc,panelBg);
    return (INT_PTR)panelBrush(dc,panelBg);
   }
   case WM_DRAWITEM:{
    auto item=(DRAWITEMSTRUCT*)l;
    if(item->CtlType!=ODT_STATIC)return FALSE;
    RECT line=item->rcItem;line.bottom=line.top+1;
    FillRect(item->hDC,&line,panelBrush(item->hDC,RGB(76,76,76)));
    return TRUE;
   }
   case WM_TIMER:
    if(w==1&&d)d->updatePanel(h);
    return TRUE;
   case WM_COMMAND:
    if(LOWORD(w)==IDOK){
     DWORD v=panelProfile(h);
     if(RegSetKeyValueW(HKEY_CURRENT_USER,key,L"Profile",REG_DWORD,&v,sizeof v)){
      MessageBoxW(h,L"Cannot save profile.",L"UMC22",MB_OK);return TRUE;
     }
     EndDialog(h,100+v);return TRUE;
    }
    if(LOWORD(w)==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
    if(HIWORD(w)==BN_CLICKED&&d)d->updatePanel(h);
    return TRUE;
   case WM_CLOSE:EndDialog(h,IDCANCEL);return TRUE;
  }
  return FALSE;
 }
 INT_PTR showPanel(){
  // PMv2 lets the dialog manager rescale the template and its font on monitor
  // changes. Never change the host process's DPI policy.
  auto setContext=(decltype(&SetThreadDpiAwarenessContext))
    GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetThreadDpiAwarenessContext");
  auto previous=setContext?setContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2):nullptr;
  INT_PTR result=DialogBoxParamW((HINSTANCE)&__ImageBase,MAKEINTRESOURCEW(IDD_PANEL),
                                 GetActiveWindow(),panel,(LPARAM)this);
  if(previous)setContext(previous);
  return result;
 }
