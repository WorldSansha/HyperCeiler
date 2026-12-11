/* SPDX-License-Identifier: AGPL-3.0-or-later */
#pragma once
#include "home_dynamic_layout.h"
#include "home_feature_code.h"
namespace home_folder_title {
struct Sites {
    uint32_t color=0, font=0, thread=0, statics=0, nursery=0, allocation=0, end_register=0;
    int32_t color_frame=0, font_frame=0;
};
// Locate the desktop folder's own text-style consumer, including its anonymous
// closure. No instruction address, pool entry or frame operand is a version table.
template<class TitleSize>
inline bool resolve(const home_dynamic::Body &b, uint32_t base,
                    uint32_t reactive_value, TitleSize title_size, Sites &out) {
    using namespace home_dynamic;
    Sites s; unsigned colors=0, fonts=0;
    for(size_t i=6;i+4<b.size();++i) {
        uint32_t callee=0;
        if(!target(b[i-6],base+uint32_t((i-6)*4),callee) || callee!=reactive_value
            || (b[i-5]&0xfff8001fu)!=0x37200000u
            || (b[i-4]&0xff80001fu)!=0x91000001u || rn(b[i-4])!=27
            || !ux(b[i-3],1,1) || (b[i-2]&0xfc000000u)!=0x14000000u
            || (b[i-1]&0xff80001fu)!=0x91000001u || rn(b[i-1])!=27) continue;
        // The second branch's pool load is at i, and the two color arms join i+1.
        if(!ux(b[i],1,1) || !stx(b[i+1],29,1) || !ux(b[i+2],26,0)
            || !ux(b[i+3],0,0) || b[i+4]!=0x6b16001fu)continue;
        int32_t tb=static_cast<int32_t>(b[i-5]<<13)>>18;
        int32_t jump=static_cast<int32_t>(b[i-2]<<6)>>6;
        if(tb!=4 || jump!=3 || !slot(imm9(b[i+1])))continue;
        ++colors;s.color=uint32_t((i+1)*4);s.color_frame=imm9(b[i+1]);
        s.thread=uoff(b[i+2]);s.statics=uoff(b[i+3]);
    }
    if(colors!=1)return false;
    for(size_t i=1;i+12<b.size();++i) {
        uint32_t callee=0;
        if(!std_(b[i],29,0) || !slot(imm9(b[i]))
            || !target(b[i-1],base+uint32_t((i-1)*4),callee) || !title_size(callee))continue;
        // Preserve the original style allocator call and GC return PC. Splice only
        // the later double load and the original nursery fast-path input window.
        for(size_t j=i+1;j+7<b.size() && j<i+24;++j) {
            if(!ldd(b[j],29,0) || imm9(b[j])!=imm9(b[i])
                || (b[j+1]&0xffc003ffu)!=0xa9400341u
                || (b[j+2]&0xffc003ffu)!=0x91000021u || (b[j+3]&0xfffffc1fu)!=0xeb01001fu
                || (b[j+4]&0xff00001fu)!=0x54000009u)continue;
            // Original font style consumes this color slot; reject other closures.
            unsigned end_register=(b[j+1]>>10)&31;
            if((end_register!=2 && end_register!=4) || rn(b[j+3])!=end_register)continue;
            bool color=false, boxed=false;
            for(size_t k=i+1;k<j;++k)if((b[k]&0xffe00fe0u)==(0xf8400000u|(29<<5)) && imm9(b[k])==s.color_frame
                && k+1<j && (b[k+1]&0xffe0001fu)==(0xb8000000u|rd(b[k])))color=true;
            for(size_t k=j+5;k<b.size() && k<j+12;++k)if(std_(b[k],1,0) && imm9(b[k])==7)boxed=true;
            uint32_t allocation=(b[j+2]>>10)&4095;
            if(!color || !boxed || !allocation || (allocation&15))continue;
            ++fonts;s.font=uint32_t(j*4);s.font_frame=imm9(b[i]);
            s.nursery=((b[j+1]>>15)&127)*8;s.allocation=allocation;s.end_register=end_register;
        }
    }
    if(fonts!=1 || !s.thread || !s.statics || !s.nursery)return false;
    out=s;return true;
}

struct LayoutSite {
    uint32_t va = 0;
    int32_t receiver = 0, top_padding = 0, height = 0;
};

struct Feature {
    uint32_t style = 0;
    Sites sites;
    LayoutSite layout;
};

inline std::optional<Feature> resolve_feature(const home_layout::features::Code &code,
    uint32_t reactive, uint32_t grid_config) {
    using namespace home_dynamic;
    Feature result;
    for (const auto &[owner, body] : code.functions()) {
        // The folder style immediately spills its closure context from x1.
        // The home-widget caption has a similar style but captures through x2.
        if (body.size() < 7 || !frame_size(body) || body[3] != 0xf9400ba0u
            || !ldw(body[4], 0, 1) || body[5] != 0x8b1c8021u || !stx(body[6], 29, 1)
            || !frame_slot(body, imm9(body[6]))) continue;
        Sites sites;
        if (!resolve(body, owner, reactive, [&](uint32_t callee) {
                Body getter, scalar;
                if (!code.body(callee, getter) || getter.size() < 4) return false;
                const size_t tail = getter.size() - 4;
                uint32_t leaf = 0, grid = 0;
                return target(getter[tail], callee + static_cast<uint32_t>(tail * 4), leaf)
                    && getter[tail + 1] == 0xaa1d03efu && getter[tail + 2] == 0xa8c179fdu
                    && getter[tail + 3] == 0xd65f03c0u && code.prefix(leaf, 10, scalar)
                    && scalar[0] == 0xa9bf79fdu && scalar[1] == 0xaa0f03fdu && scalar[2] == 0xaa0103e0u
                    && target(scalar[3], leaf + 12, grid) && grid == grid_config
                    && ldw(scalar[4], 0, 1) && scalar[5] == 0x8b1c8021u && ldd(scalar[6], 1, 0)
                    && scalar[7] == 0xaa1d03efu && scalar[8] == 0xa8c179fdu && scalar[9] == 0xd65f03c0u;
            }, sites) || !frame_slot(body, sites.color_frame) || !frame_slot(body, sites.font_frame)) continue;
        if (result.style) return {};
        result.style = owner;
        result.sites = sites;
    }
    if (!result.style) return {};

    // The outer builder passes the top padding to _buildText, then boxes the
    // product of GridConfig text height and number of lines for its own constraints.
    for (const auto &[owner, body] : code.functions()) {
        if (!frame_size(body)) continue;
        for (size_t i = 1; i + 16 < body.size(); ++i) {
            uint32_t callee = 0;
            if (!ldd(body[i - 1], 29, 1) || body[i] != 0x1e600822u || !ldx(body[i + 1], 29, 1)
                || !ldd(body[i + 2], 29, 0) || !std_(body[i + 3], 29, 2)
                || !target(body[i + 4], owner + static_cast<uint32_t>((i + 4) * 4), callee)
                || !ldd(body[i + 16], 29, 0)) continue;
            Body renderer;
            if (!code.prefix(callee, 13, renderer) || !frame_size(renderer)
                || !stx(renderer[3], 29, 1) || !std_(renderer[4], 29, 0)
                || !movz(renderer[5], 1) || !ldd(renderer[11], 29, 0)
                || imm9(renderer[4]) != imm9(renderer[11])) continue;
            const int32_t receiver = imm9(body[i + 1]), top_padding = imm9(body[i + 2]), height = imm9(body[i + 3]);
            if (!frame_slot(body, receiver) || !frame_slot(body, top_padding) || !frame_slot(body, height)
                || !std_(body[7], 29, 0) || imm9(body[7]) != top_padding
                || imm9(body[i + 16]) != height) continue;
            if (result.layout.va) return {};
            result.layout = {owner + static_cast<uint32_t>(i * 4), receiver, top_padding, height};
        }
    }
    return result;
}
}
