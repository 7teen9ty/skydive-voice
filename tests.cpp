#include "Gate.hpp"
#include "Languages.hpp"
#include <codecvt>
#include <locale>
#include <cassert>
#include <cmath>
#include <iostream>
#include <utility>
using namespace std;
using Trace = vector<pair<int,string>>;

// Virtual milliseconds, identical timestamped source for both readers.
// A frame reflects the screen at the beginning of each cycle.
template<bool multi>
int replay(const Trace& trace, int work, int period, const string& expected) {
    Gate gate;
    size_t pos = 0;
    int first = -1;
    string spoken;
    for (int t=0; t<=12000; t+=period) {
        while (pos+1<trace.size() && trace[pos+1].first<=t) ++pos;
        auto delta = gate.poll(trace[pos].second,(t+work)/1000.);
        if (delta.empty()) continue;
        if (multi) {
            // C++17 still provides this test-only UTF-8 converter. Keep
            // -Werror for everything else, including production headers.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
            std::wstring_convert<std::codecvt_utf8_utf16<char16_t>,char16_t> conv;
            assert(lang::choose(conv.from_bytes(delta),true)==lang::Route::primary);
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
        }
        if (first<0) first=t+work;
        if (!spoken.empty()) spoken+=" ";
        spoken+=delta;
    }
    assert(spoken==expected);
    return first;
}

int main() {
    Trace shortText{{0,"Да"}};
    Trace stream{{0,"Первый"},{250,"Первый ответ."},{500,"Первый ответ. И"},
                 {750,"Первый ответ. И ещё"},{1000,"Первый ответ. И ещё один."}};
    for (auto trace : {shortText,stream}) {
        string expected=trace.back().second;
        int end=trace.back().first;
        for (int work : {0,150,400}) {
            int period=work+lround(restSeconds(work/1000.)*1000);
            int fast=replay<false>(trace,work,period,expected);
            int multi=replay<true>(trace,work,period,expected);
            cout << (end ? "stream" : "short") << " work=" << work
                 << " ms, Fast=" << fast << " Multi=" << multi << " ms\n";
            assert(fast==multi);
            if (!work) assert(multi==(end ? 500 : 250));
        }
    }
    using namespace lang;
    assert(compatible("en-US","EN_us"));
    assert(!compatible("en-US","en-GB"));
    assert(!compatible("ru-RU","uk-UA"));
    assert(!compatible("sr-Cyrl","sr-Latn"));
    assert(!compatible("zh-Hans","zh-TW"));
    assert(compatible("zh-Hant","zh_TW"));
    assert(!compatible("zh-Hant","zh-Hans"));
    assert(!compatible("ja-JP",""));
    Pair p{"en-US","en_US","one"};
    assert(first({},"ru-RU")==-1 && first({p},"ru-RU")==-1);
    assert(first({p},"en-US")==0);
    assert(verified(p,"one","en-US"));
    assert(!verified(p,"","") && !verified(p,"two","en-US") && !verified(p,"one","fr-FR"));
    assert(choose(u"",false)==Route::skip && choose(u"  ",true)==Route::skip);
    assert(choose(u"Да!",true)==Route::primary && choose(u"OK",true)==Route::secondary);
    assert(choose(u"аA",true)==Route::skip && choose(u"42?",true)==Route::skip);
    assert(choose(u"Ї",true)==Route::skip && choose(u"中文",true)==Route::skip);
    assert(choose(u"42?",false)==Route::primary && choose(u"中文",false)==Route::primary);
    assert(state(false,0)==State::failure && state(false,1)==State::failure);
    assert(state(true,0)==State::empty && state(true,1)==State::ready);
    cout << "OK: locale, script, missing/changed voice, routing, Vision status\n";
    Gate g;
    assert(g.poll("Шум",0).empty());
    assert(g.poll("",.25).empty());
    assert(g.poll("Раз два",.50).empty());
    assert(g.poll("Раз\nдва",.75)=="Раз два");
    assert(g.poll("Раз два",1).empty());
    assert(g.poll("шум",1.25).empty());
    assert(g.poll("Раз два",1.5).empty());
    assert(g.poll("Раз два",1.75).empty());
    auto pairFrames=[&](string text,double t,bool busy=false){
        assert(g.poll(text,t,busy).empty());
        return g.poll(text,t+.25,busy);
    };
    assert(pairFrames("Раз два три четыре",2)=="три четыре");
    assert(pairFrames("три четыре пять",3)=="пять");
    assert(pairFrames("четыре пять",4).empty());
    assert(pairFrames("Новый",5,true).empty());
    assert(pairFrames("Новый ответ",6,true).empty());
    assert(g.poll("Новый ответ",7)=="Новый ответ");
    assert(g.stableWait==.25 && g.voiceWait==.75);
    assert(pairFrames("Раз два",8).empty());
    Gate window;
    int captures=0;
    for (auto ids : {vector<unsigned>{12,14},vector<unsigned>{14}}) {
        if (none_of(ids.begin(),ids.end(),[](unsigned id){
            return matchesWindow(id,21,true,12,21);
        })) break;
        assert(window.poll("Не читать",captures*.25).empty());
        ++captures;
    }
    assert(captures==1);
    assert(!matchesWindow(12,22,true,12,21));
    assert(!matchesWindow(12,21,false,12,21));
    cout << "OK: поток, шум, переносы, повторы, прокрутка, занятый голос, фильтр окна\n";
}
