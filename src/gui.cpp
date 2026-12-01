// SPDX-License-Identifier: GPL-2.0-only
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include "batch.hpp"
#include <thread>
#include <stdexcept>
#include <memory>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <array>
#include <optional>
namespace {
std::wstring wide(const std::string& s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);if(!n)throw std::runtime_error("Invalid UTF-8");std::wstring w(n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),w.data(),n);return w;}
std::string utf8(const std::wstring& s){if(s.empty())return {};int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0,nullptr,nullptr);if(!n)throw std::runtime_error("Invalid UTF-16");std::string t(n,'\0');WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),t.data(),n,nullptr,nullptr);return t;}
std::wstring get(HWND h){int n=GetWindowTextLengthW(h);std::wstring s(n+1,L'\0');s.resize(GetWindowTextW(h,s.data(),n+1));return s;}
std::wstring openfile(HWND h,const wchar_t* filter){std::wstring p(32768,L'\0');OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=h;o.lpstrFile=p.data();o.nMaxFile=static_cast<DWORD>(p.size());o.lpstrFilter=filter;o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;if(!GetOpenFileNameW(&o))return {};p.resize(wcslen(p.c_str()));return p;}
std::wstring save_deck_path(HWND owner) {
    std::wstring path(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrFilter = L"CEA input deck\0*.inp\0All files\0*.*\0";
    dialog.lpstrDefExt = L"inp";
    dialog.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetSaveFileNameW(&dialog)) return {};
    path.resize(wcslen(path.c_str()));
    return path;
}
constexpr int first_weight_id = 100;
constexpr std::size_t ingredient_rows = 6;

struct RocketBlendFields {
    struct Row { HWND species{}, weight{}; };
    std::array<Row, ingredient_rows> rows;
    HWND total{};

    std::vector<arr::RocketIngredient> ingredients() const {
        std::vector<arr::RocketIngredient> result;
        for (const auto& row : rows) {
            auto species = utf8(get(row.species));
            const auto first = species.find_first_not_of(" \t");
            if (first == std::string::npos) species.clear();
            else species = species.substr(first, species.find_last_not_of(" \t") - first + 1);
            auto weight = utf8(get(row.weight));
            if (!species.empty() || weight.find_first_not_of(" \t") != std::string::npos) {
                result.push_back({std::move(species), std::move(weight)});
            }
        }
        return result;
    }

    void update_total() const {
        if (!total) return;
        double sum = 0;
        for (const auto& row : rows) {
            std::wistringstream input(get(row.weight));
            input.imbue(std::locale::classic());
            if ((input >> std::ws).eof()) continue;
            double weight;
            wchar_t trailing;
            if (!(input >> weight) || !std::isfinite(weight) || weight <= 0 ||
                input >> trailing || !std::isfinite(sum += weight)) {
                SetWindowTextW(total, L"Invalid");
                return;
            }
        }
        std::wostringstream text;
        text.imbue(std::locale::classic());
        text << sum;
        SetWindowTextW(total, text.str().c_str());
    }
};

struct RocketDialog {
    std::optional<arr::Case> result;
    RocketBlendFields fuel, oxidizer;
    std::array<HWND, 5> conditions{};
};

INT_PTR CALLBACK rocket_dialog(HWND window, UINT message, WPARAM command, LPARAM data) {
    try {
        if (message == WM_INITDIALOG) {
            SetWindowLongPtrW(window, DWLP_USER, data);
            auto& dialog = *reinterpret_cast<RocketDialog*>(data);
            SetWindowTextW(window, L"Rocket sweep");
            const auto control = [&](const wchar_t* cls, const wchar_t* caption, DWORD style,
                                     RECT area, int id = 0) {
                MapDialogRect(window, &area);
                HWND child = CreateWindowExW(wcscmp(cls, L"EDIT") == 0 ? WS_EX_CLIENTEDGE : 0,
                    cls, caption, WS_CHILD | WS_VISIBLE | style, area.left, area.top,
                    area.right - area.left, area.bottom - area.top, window,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
                if (!child) throw std::runtime_error("Cannot create rocket sweep control");
                SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
                return child;
            };
            const auto blend = [&](const wchar_t* title, int x, RocketBlendFields& fields, int weight_id) {
                control(L"BUTTON", title, BS_GROUPBOX, {x, 6, x + 192, 143});
                control(L"STATIC", L"CEA species name", 0, {x + 10, 21, x + 127, 33});
                control(L"STATIC", L"Weight (g)", 0, {x + 133, 21, x + 182, 33});
                for (std::size_t i = 0; i < fields.rows.size(); ++i) {
                    const int y = 34 + 15 * static_cast<int>(i);
                    fields.rows[i].species = control(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                                                     {x + 10, y, x + 127, y + 14});
                    fields.rows[i].weight = control(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL | ES_RIGHT,
                                                     {x + 133, y, x + 182, y + 14},
                                                     weight_id + static_cast<int>(i));
                }
                control(L"STATIC", L"Total weight (g)", SS_RIGHT, {x + 43, 128, x + 127, 140});
                fields.total = control(L"STATIC", L"0", SS_RIGHT, {x + 133, 128, x + 182, 140});
            };
            blend(L"Fuel", 8, dialog.fuel, first_weight_id);
            blend(L"Oxidizer", 208, dialog.oxidizer, first_weight_id + static_cast<int>(ingredient_rows));

            control(L"BUTTON", L"Operating conditions", BS_GROUPBOX, {8, 150, 400, 244});
            const auto condition = [&](std::size_t index, const wchar_t* caption, const wchar_t* initial,
                                       int x, int y, int field_right) {
                control(L"STATIC", caption, 0, {x, y + 2, x + 110, y + 14});
                dialog.conditions[index] = control(L"EDIT", initial, WS_TABSTOP | ES_AUTOHSCROLL,
                                                  {x + 113, y, field_right, y + 15});
            };
            condition(0, L"Chamber pressure (bar)", L"", 18, 165, 194);
            condition(1, L"Fuel temperature (K)", L"298.15", 18, 184, 194);
            condition(2, L"Oxidizer temperature (K)", L"298.15", 211, 184, 390);
            condition(3, L"O/F mass ratios", L"", 18, 203, 194);
            condition(4, L"Expansion ratios (Ae/At)", L"", 211, 203, 390);
            control(L"STATIC", L"Separate points with spaces or commas. All combinations run.", 0,
                    {18, 225, 390, 239});
            control(L"BUTTON", L"Run sweep", BS_DEFPUSHBUTTON | WS_TABSTOP, {270, 251, 333, 268}, IDOK);
            control(L"BUTTON", L"Cancel", WS_TABSTOP, {340, 251, 400, 268}, IDCANCEL);
            SetFocus(dialog.fuel.rows.front().species);
            return FALSE;
        }
        if (message == WM_COMMAND && LOWORD(command) == IDOK) {
            auto& dialog = *reinterpret_cast<RocketDialog*>(GetWindowLongPtrW(window, DWLP_USER));
            const auto condition = [&](std::size_t index) { return utf8(get(dialog.conditions[index])); };
            dialog.result = arr::make_rocket_sweep({
                dialog.fuel.ingredients(), dialog.oxidizer.ingredients(),
                condition(0), condition(1), condition(2), condition(3), condition(4)
            });
            EndDialog(window, IDOK);
            return TRUE;
        }
        if (message == WM_COMMAND && HIWORD(command) == EN_CHANGE) {
            const int index = LOWORD(command) - first_weight_id;
            if (index >= 0 && index < 2 * static_cast<int>(ingredient_rows)) {
                auto& dialog = *reinterpret_cast<RocketDialog*>(GetWindowLongPtrW(window, DWLP_USER));
                auto& blend = index < static_cast<int>(ingredient_rows) ? dialog.fuel : dialog.oxidizer;
                blend.update_total();
                return TRUE;
            }
        }
        if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(command) == IDCANCEL)) {
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
    } catch (const std::exception& error) {
        MessageBoxW(window, wide(error.what()).c_str(), L"Rocket sweep", MB_OK | MB_ICONERROR);
        if (message == WM_INITDIALOG) EndDialog(window, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

std::optional<arr::Case> rocket_sweep(HWND parent) {
    // A resource-free dialog template with no menu, custom class or title.
    struct alignas(DWORD) Template {
        DLGTEMPLATE dialog;
        WORD menu, window_class, title;
    } layout{};
    layout.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
    layout.dialog.cx = 408;
    layout.dialog.cy = 276;
    RocketDialog state;
    const auto result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &layout.dialog, parent,
                                                rocket_dialog, reinterpret_cast<LPARAM>(&state));
    if (result == -1) throw std::runtime_error("Cannot open the rocket sweep dialog");
    if (result != IDOK) return std::nullopt;
    return std::move(state.result);
}

arr::fs::path bundled_cea() {
    std::wstring executable(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!size || size >= executable.size()) return {};
    executable.resize(size);
    return arr::fs::path(executable).parent_path() / L"cea";
}
struct App{HWND win{},solver{},data{},out{},base{},timeout{},api{},manifest{},report{},status{},runbtn{},cancelbtn{},templatefile{},sid{},param{},lo{},hi{},step{};
 HWND equilibrium_mode{}, first_state{}, first_key{}, second_state{}, second_key{}, species_input{};std::thread worker;std::atomic_bool cancel{false},busy{false};std::atomic_size_t finished{0},total{0};arr::fs::path last;std::string result;
 HWND ctl(const wchar_t* cls,const wchar_t* name,int x,int y,int w,int h,DWORD style=0,int id=0){auto z=CreateWindowExW(wcscmp(cls,L"EDIT")==0?WS_EX_CLIENTEDGE:0,cls,name,WS_CHILD|WS_VISIBLE|style,x,y,w,h,win,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);if(!z)throw std::runtime_error("Cannot create GUI control");SendMessageW(z,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);return z;}
 HWND edit(const wchar_t* name,int x,int y,int w,int h=26,DWORD style=ES_AUTOHSCROLL){auto z=ctl(L"EDIT",name,x,y,w,h,style|WS_TABSTOP);SendMessageW(z,EM_SETLIMITTEXT,8*1024*1024,0);return z;}
 void label(const wchar_t* name,int x,int y,int w){ctl(L"STATIC",name,x,y,w,24);}
 HWND btn(const wchar_t* name,int x,int y,int w,int id){return ctl(L"BUTTON",name,x,y,w,28,WS_TABSTOP,id);}
 void init(){label(L"CEA / API worker executable",12,12,174);solver=edit(L"",190,10,530);btn(L"Browse",730,10,100,1);label(L"CEA data directory (optional)",12,45,174);data=edit(L"",190,43,640);label(L"New output directory",12,78,174);out=edit(L"",190,76,640);label(L"Manifest base directory",12,111,174);base=edit(arr::fs::current_path().c_str(),190,109,640);label(L"Timeout (s)",12,144,174);timeout=edit(L"60",190,142,80);btn(L"Import CSV / TSV",280,142,142,2);btn(L"Paste Excel",432,142,120,3);btn(L"Preview",562,142,100,4);runbtn=btn(L"Run batch",672,142,158,5);label(L"Template file",12,179,110);templatefile=edit(L"",125,177,595);btn(L"Browse",730,177,100,6);label(L"ID",12,212,45);sid=edit(L"scan",50,209,90);label(L"Parameter",150,212,80);param=edit(L"temperature_K",230,209,125);label(L"Start",365,212,42);lo=edit(L"300",405,209,65);label(L"Stop",480,212,40);hi=edit(L"500",520,209,65);label(L"Step",595,212,38);step=edit(L"50",633,209,65);btn(L"Add sweep",708,209,122,7);label(L"Editable manifest (CSV or TSV; paths relative to base directory)",12,247,810);manifest=edit(L"case_id,deck_file,parameter,start,stop,step\r\n",12,272,818,166,ES_MULTILINE|ES_AUTOVSCROLL|ES_AUTOHSCROLL|WS_VSCROLL|WS_HSCROLL);api=ctl(L"BUTTON",L"C API mode (structured equilibrium decks)",12,444,330,24,BS_AUTOCHECKBOX|WS_TABSTOP,10);label(L"Preview / run status",350,448,470);report=edit(L"",12,473,818,155,ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL);cancelbtn=btn(L"Cancel",12,638,100,8);EnableWindow(cancelbtn,FALSE);btn(L"Open last run",122,638,140,9);status=ctl(L"STATIC",L"Ready",280,643,550,24);label(L"Equilibrium", 12, 678, 94);
 equilibrium_mode = combo(12, 706, 70, 12);
 for (const auto& mode : arr::modes) add_choice(equilibrium_mode, mode.name);
 SendMessageW(equilibrium_mode, CB_SETCURSEL, 0, 0);
 label(L"First state", 96, 678, 140);
 first_key = combo(96, 706, 148);
 first_state = edit(L"300", 250, 706, 69);
 label(L"Second state", 329, 678, 140);
 second_key = combo(329, 706, 148);
 second_state = edit(L"1", 483, 706, 69);
 refresh_equilibrium_fields();
 label(L"Species and mass amounts", 565, 678, 212);
 species_input = edit(L"Ar 1", 565, 706, 265, 59, ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL);
 btn(L"Save equilibrium deck", 12, 743, 175, 11);
 btn(L"Rocket sweep...", 198, 743, 132, 13);
 btn(L"View CEA output", 341, 743, 140, 14);
 SetTimer(win,1,150,nullptr);}
 HWND combo(int x, int y, int width, int id = 0) {
     return ctl(L"COMBOBOX", L"", x, y, width, 132, CBS_DROPDOWNLIST | WS_TABSTOP, id);
 }
 void add_choice(HWND selector, std::string_view value) {
     const auto text = wide(std::string(value));
     SendMessageW(selector, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
 }
 const arr::ModeSpec& selected_equilibrium() {
     const auto index = SendMessageW(equilibrium_mode, CB_GETCURSEL, 0, 0);
     return arr::modes.at(static_cast<size_t>(index));
 }
 void refresh_equilibrium_fields() {
     const auto& mode = selected_equilibrium();
     SendMessageW(first_key, CB_RESETCONTENT, 0, 0);
     SendMessageW(second_key, CB_RESETCONTENT, 0, 0);
     for (const auto& field : arr::state_fields) {
         if (field.constraint == mode.first) add_choice(first_key, field.key);
         if (field.constraint == mode.second) add_choice(second_key, field.key);
     }
     SendMessageW(first_key, CB_SETCURSEL, 0, 0);
     SendMessageW(second_key, CB_SETCURSEL, 0, 0);
 }
 void save_equilibrium() {
     std::ostringstream deck;
     deck << selected_equilibrium().header << '\n'
          << utf8(get(first_key)) << ' ' << utf8(get(first_state)) << '\n'
          << utf8(get(second_key)) << ' ' << utf8(get(second_state)) << '\n';
     std::istringstream species(utf8(get(species_input)));
     for (std::string line; std::getline(species, line);) {
         if (line.find_first_not_of(" \t\r") != std::string::npos) deck << "species " << line << '\n';
     }
     const auto input = deck.str();
     std::istringstream stream(input);
     arr::parse_equilibrium_case(stream);
     const auto file = save_deck_path(win);
     if (file.empty()) return;
     arr::write(file, input);
     SetWindowTextW(templatefile, file.c_str());
     SetWindowTextW(report, L"Equilibrium deck saved. Reference the file in the batch manifest and select C API mode.");
 }
 std::vector<arr::Case> cases(){return arr::parse_manifest(utf8(get(manifest)),arr::fs::path(get(base)));}
 void start_run(arr::Config cfg, std::vector<arr::Case> cases) {
     if (busy) throw std::runtime_error("A batch is already running");
     if (worker.joinable()) worker.join();
     const auto text = get(timeout);
     size_t consumed = 0;
     const auto seconds = std::stoul(text, &consumed);
     if (consumed != text.size() || seconds < 1 || seconds > 86400) {
         throw std::runtime_error("Timeout must be 1–86400 seconds");
     }
     cfg.timeout = static_cast<unsigned>(seconds);
     if (cfg.solver.empty() || cfg.output.empty()) {
         throw std::runtime_error("Specify executable and new output directory");
     }
     cancel = false;
     finished = 0;
     total = cases.size();
     result.clear();
     last = arr::fs::absolute(cfg.output);
     busy = true;
     EnableWindow(runbtn, FALSE);
     EnableWindow(cancelbtn, TRUE);
     try {
         worker = std::thread([this, cfg, cases = std::move(cases)] {
             try {
                 const int rc = arr::run(cfg, cases, cancel,
                     [this](size_t n, size_t, const std::string&) { finished = n; });
                 result = "Batch finished, exit status " + std::to_string(rc) +
                          ". Review case_status.csv and per-case outputs.";
             } catch (const std::exception& error) {
                 result = error.what();
             }
             busy = false;
         });
     } catch (...) {
         busy = false;
         EnableWindow(runbtn, TRUE);
         EnableWindow(cancelbtn, FALSE);
         throw;
     }
 }
 void run_rocket() {
     if (busy) throw std::runtime_error("A batch is already running");
     const auto item = rocket_sweep(win);
     if (!item) return;
     arr::Config cfg{get(solver), get(data), get(out)};
     const auto bundled = bundled_cea();
     const auto native = bundled / L"bin" / L"cea.exe";
     if (cfg.solver.empty() || SendMessageW(api, BM_GETCHECK, 0, 0) == BST_CHECKED) {
         if (!bundled.empty() && arr::fs::is_regular_file(native)) cfg.solver = native;
         else throw std::runtime_error("Select the native CEA executable before running a rocket sweep");
     }
     if (cfg.data.empty() && cfg.solver == native) cfg.data = bundled / L"data";
     if (cfg.output.empty()) {
         const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
         cfg.output = arr::fs::temp_directory_path() / ("arrcea-rocket-" + std::to_string(stamp));
     }
     start_run(cfg, {*item});
 }
 void view_output() {
     if (busy) throw std::runtime_error("Wait for the batch to finish");
     if (worker.joinable()) tick();
     if (last.empty()) throw std::runtime_error("No batch output is available");
     const auto job = last / L"job_1";
     const auto file = arr::fs::is_regular_file(job / L"case.out") ? job / L"case.out" : job / L"process.log";
     if (!arr::fs::is_regular_file(file)) throw std::runtime_error("No batch output is available");
     const auto output = arr::read(file);
     std::wstring display;
     for (const unsigned char character : output) {
         if (character == '\r') continue;
         if (character == '\n') display += L"\r\n";
         else if (character == '\t' || (character >= 32 && character < 127)) display += character;
     }
     SetWindowTextW(report, display.c_str());
 }
 void action(int id){if(id==13){run_rocket();}else if(id==14){view_output();}else if(id==11){save_equilibrium();}else if(id==1){auto p=openfile(win,L"Executable\0*.exe\0All files\0*.*\0");if(!p.empty())SetWindowTextW(solver,p.c_str());}else if(id==2){auto p=openfile(win,L"CSV or TSV\0*.csv;*.tsv;*.txt\0All files\0*.*\0");if(!p.empty()){auto s=wide(arr::read(p));SetWindowTextW(manifest,s.c_str());SetWindowTextW(base,arr::fs::path(p).parent_path().c_str());}}else if(id==3){if(!OpenClipboard(win))throw std::runtime_error("Cannot open clipboard");HANDLE h=GetClipboardData(CF_UNICODETEXT);if(!h){CloseClipboard();throw std::runtime_error("No Unicode text on clipboard");}auto p=static_cast<const wchar_t*>(GlobalLock(h));if(!p){CloseClipboard();throw std::runtime_error("Cannot read clipboard");}std::wstring s=p;GlobalUnlock(h);CloseClipboard();SetWindowTextW(manifest,s.c_str());}else if(id==4){auto p=wide(arr::preview(cases()));SetWindowTextW(report,p.c_str());}else if(id==6){auto p=openfile(win,L"CEA input/template\0*.inp;*.txt\0All files\0*.*\0");if(!p.empty())SetWindowTextW(templatefile,p.c_str());}else if(id==7){auto generated=arr::sweep_manifest(utf8(get(sid)),utf8(get(templatefile)),utf8(get(param)),utf8(get(lo)),utf8(get(hi)),utf8(get(step)));auto old=utf8(get(manifest));auto row=generated.substr(generated.find('\n')+1);if(old=="case_id,deck_file,parameter,start,stop,step\r\n"||old.empty())old=generated;else{auto head=old.substr(0,old.find_first_of("\r\n"));if(head!="case_id,deck_file,parameter,start,stop,step"&&head!="\"case_id\",\"deck_file\",\"parameter\",\"start\",\"stop\",\"step\"")throw std::runtime_error("Add sweep requires the six standard columns in order");if(old.back()!='\n')old+="\r\n";old+=row;}auto check=arr::parse_manifest(old,arr::fs::path(get(base)));SetWindowTextW(manifest,wide(old).c_str());SetWindowTextW(report,wide(arr::preview(check)).c_str());}else if(id==5&&!busy){
     arr::Config cfg{get(solver), get(data), get(out)};
     cfg.api = SendMessageW(api, BM_GETCHECK, 0, 0) == BST_CHECKED;
     start_run(cfg, cases());
 }else if(id==8){cancel=true;}else if(id==9){if(last.empty()||!arr::fs::is_directory(last))throw std::runtime_error("No run directory available");ShellExecuteW(win,L"open",last.c_str(),nullptr,nullptr,SW_SHOWNORMAL);}}
 void tick(){if(busy){auto s=L"Processing "+std::to_wstring(finished.load())+L" / "+std::to_wstring(total.load());SetWindowTextW(status,s.c_str());}else if(worker.joinable()){worker.join();EnableWindow(runbtn,TRUE);EnableWindow(cancelbtn,FALSE);SetWindowTextW(status,L"Finished");SetWindowTextW(report,wide(result).c_str());}}
};
LRESULT CALLBACK proc(HWND w,UINT m,WPARAM wp,LPARAM lp){auto a=reinterpret_cast<App*>(GetWindowLongPtrW(w,GWLP_USERDATA));try{if(m==WM_NCCREATE){a=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);a->win=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(a));}if(a){if(m==WM_CREATE){a->init();return 0;}if(m==WM_COMMAND){
 if (LOWORD(wp)==12 && HIWORD(wp)==CBN_SELCHANGE) {
     a->refresh_equilibrium_fields();
     SetWindowTextW(a->first_state, L"");
     SetWindowTextW(a->second_state, L"");
 } else {
     a->action(LOWORD(wp));
 }
 return 0;}if(m==WM_TIMER){a->tick();return 0;}if(m==WM_CLOSE){if(a->busy){a->cancel=true;MessageBoxW(w,L"Cancellation requested. Close after the current process stops.",L"arrCEA",MB_OK);return 0;}if(a->worker.joinable())a->worker.join();DestroyWindow(w);return 0;}if(m==WM_DESTROY){KillTimer(w,1);PostQuitMessage(0);return 0;}}}catch(const std::exception& e){MessageBoxW(w,wide(e.what()).c_str(),L"arrCEA",MB_OK|MB_ICONERROR);if(m==WM_CREATE)return -1;return 0;}return DefWindowProcW(w,m,wp,lp);}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,LPWSTR,int show){App a;WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=h;wc.lpszClassName=L"arrCEA";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);if(!RegisterClassW(&wc))return 1;const auto title=wide("arrCEA " ARRCEA_VERSION " - NASA CEA Batch Workspace");auto w=CreateWindowExW(0,wc.lpszClassName,title.c_str(),WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,860,825,nullptr,nullptr,h,&a);if(!w)return 1;ShowWindow(w,show);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return static_cast<int>(m.wParam);}
