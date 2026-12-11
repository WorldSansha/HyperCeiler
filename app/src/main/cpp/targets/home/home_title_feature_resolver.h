/* SPDX-License-Identifier: AGPL-3.0-or-later */
#pragma once
#include "home_feature_code.h"
#include "home_icon_feature_resolver.h"
#include "home_dock_title.h"
#include <optional>

namespace home_layout::features {
struct DockTitleBuilderFeature {
    uint32_t va=0;
    DockTitlePlan plan{};
    std::array<uint32_t,2> original{};
    std::array<int32_t,8> fields{};
};
struct DockTitleFeature {uint32_t scope=0;std::array<DockTitleBuilderFeature,2> builders{};};
inline bool dock_scope_bool(const home_dynamic::Body& b,uint32_t va,const Code& code) {
    uint32_t ancestor=0;home_dynamic::Body callee;
    return b.size()==12&&b[0]==0xa9bf79fdu&&b[1]==0xaa0f03fdu&&b[2]==0xaa0103e0u
        &&home_dynamic::target(b[3],va+12,ancestor)&&code.body(ancestor,callee)
        &&b[4]==0x6b16001fu&&b[5]==0x910082d0u&&b[6]==0x9100c2d1u&&b[7]==0x9a911201u
        &&b[8]==0xaa0103e0u&&b[9]==0xaa1d03efu&&b[10]==0xa8c179fdu&&b[11]==0xd65f03c0u;
}
inline std::optional<DockTitleFeature> dock_title_feature(const Code& code) {
    using namespace home_dynamic;
    std::vector<DockTitleBuilderFeature> builders;uint32_t common_scope=0;
    for(const auto& f:code.functions()) {
        const auto& b=f.words;
        for(size_t i=5;i+11<b.size();++i) {
            uint32_t scope=0;
            if((b[i]&0xfff8001fu)!=0x36200001u||b[i+1]!=0xaa0003e1u
                ||(b[i+3]&0xfff8001fu)!=0x36200000u
                ||!target(b[i+5],f.va+uint32_t((i+5)*4),scope))continue;
            auto plan=resolve_dock_title(b,f.va,scope);Body getter,scope_body;
            // A frameless leaf can follow this getter without becoming a BL
            // destination. Validate its complete RET-terminated 20-word
            // contract, rather than mistaking that next leaf for getter code.
            if(!plan||plan->gates.size()!=2||!code.prefix(plan->hotseat_getter,20,getter)
                ||!dock_title_hotseat_getter(getter)||!code.body(scope,scope_body)||!dock_scope_bool(scope_body,scope,code))continue;
            if(common_scope&&scope!=common_scope)return {};
            DockTitleBuilderFeature next;next.va=f.va;next.plan=*plan;
            std::copy(plan->alpha_fields.begin(),plan->alpha_fields.end(),next.fields.begin());
            next.fields[6]=zimm(getter[0]);next.fields[7]=imm9(getter[3]);
            bool valid=true;
            for(unsigned j=0;j<3;++j)valid&=frame_slot(b,next.fields[j]);
            if(!valid)continue;
            for(unsigned j=0;j<2;++j)next.original[j]=b[plan->gates[j].offset/4];
            common_scope=scope;builders.push_back(std::move(next));
            if(builders.size()>2)return {};
        }
    }
    if(builders.size()!=2||builders[0].va==builders[1].va)return {};
    DockTitleFeature result;result.scope=common_scope;
    std::copy(builders.begin(),builders.end(),result.builders.begin());
    return result;
}

inline constexpr uint32_t kDesktopTitleFontPattern[] = {
    0xfc443000, 0xf85f83a0, 0xfc1a83a0, 0xb8417001, 0x8b1c8021, 0xb840b022, 0x8b1c8042,
};

struct DesktopMeasuredHeight {
    uint32_t height = 0, shadow = 0;
    int32_t measure_frame = 0, model_frame = 0;
    std::array<int32_t, 4> shadow_frames{};
};

template<class Measure, class Shadow>
inline std::optional<DesktopMeasuredHeight> desktop_measured_height(
    const home_dynamic::Body &body, uint32_t owner, uint32_t font, Measure measure, Shadow shadow) {
    using namespace home_dynamic;
    constexpr uint32_t height_pattern[] = {0xfc4003a1, 0x1e600822, 0xf84003a4, 0xfc0003a2};
    DesktopMeasuredHeight result;
    if (!unique(body, height_pattern, std::size(height_pattern), result.height)
        || result.height <= font) return {};

    const size_t height_index = result.height / 4;
    const int32_t font_frame = imm9(body[font / 4 + 2]);
    result.measure_frame = imm9(body[height_index]);
    result.model_frame = imm9(body[height_index + 2]);
    if (!frame_slot(body, result.measure_frame) || !frame_slot(body, result.model_frame)
        || imm9(body[height_index + 3]) != font_frame) return {};

    unsigned measure_hits = 0, shadow_hits = 0;
    for (size_t i = font / 4 + 4; i < body.size(); ++i) {
        uint32_t callee = 0;
        if (!target(body[i], owner + static_cast<uint32_t>(i * 4), callee)) continue;
        if (i + 1 < height_index && std_(body[i + 1], 29, 0)
            && imm9(body[i + 1]) == result.measure_frame && measure(callee)) ++measure_hits;
        if (i < height_index + 8) continue;
        // The normal shadow renderer receives its height in d0 after the two height paths join.
        if (!ldx(body[i - 4], 29, 1) || !ldx(body[i - 3], 29, 2)
            || !ldx(body[i - 2], 29, 3) || !ldd(body[i - 1], 29, 1) || !shadow(callee)) continue;
        for (size_t arg = 0; arg < result.shadow_frames.size(); ++arg) {
            const int32_t frame = imm9(body[i - 4 + arg]);
            if (!frame_slot(body, frame)) return {};
            result.shadow_frames[arg] = frame;
        }
        result.shadow = static_cast<uint32_t>((i - 4) * 4);
        ++shadow_hits;
    }
    if (measure_hits != 1 || shadow_hits != 1) return {};
    return result;
}

struct DesktopMeasuredTitle {
    uint32_t owner = 0, font = 0, reactive = 0;
    DesktopMeasuredHeight heights;
};

// The same reactive object supplies the font and the measured line height. The shadow
// consumer spills both scalar arguments before its first call and then reads both extents.
inline std::optional<DesktopMeasuredTitle> desktop_measured_title_feature(const Code &code) {
    using namespace home_dynamic;
    std::optional<DesktopMeasuredTitle> result;
    for (const auto &[owner, body] : code.functions()) {
        uint32_t font = 0, reactive = 0;
        if (!frame_size(body) || !unique(body, kDesktopTitleFontPattern, std::size(kDesktopTitleFontPattern), font)) continue;
        const size_t i = font / 4;
        if (!i || i + 7 >= body.size() || (body[i + 7] & 0xfff8001fu) != 0x37200002u
            || !frame_slot(body, imm9(body[i + 1])) || !frame_slot(body, imm9(body[i + 2]))
            || !target(body[i - 1], owner + font - 4, reactive)) continue;
        const auto heights = desktop_measured_height(body, owner, font, [&](uint32_t callee) {
            Body getter;
            if (!code.body(callee, getter) || getter.size() < 9) return false;
            const size_t tail = getter.size() - 9;
            uint32_t value = 0;
            return ldw(getter[tail], 0, 1) && getter[tail + 1] == 0x8b1c8021u
                && target(getter[tail + 2], callee + static_cast<uint32_t>((tail + 2) * 4), value)
                && value == reactive && ldw(getter[tail + 3], 0, 1) && getter[tail + 4] == 0x8b1c8021u
                && ldd(getter[tail + 5], 1, 0) && getter[tail + 6] == 0xaa1d03efu
                && getter[tail + 7] == 0xa8c179fdu && getter[tail + 8] == 0xd65f03c0u;
        }, [&](uint32_t callee) {
            Body shadow;
            uint32_t dimensions = 0;
            return code.prefix(callee, 12, shadow) && frame_size(shadow)
                && shadow[3] == 0xaa0103e4u && shadow[4] == 0xaa0203e0u && stx(shadow[5], 29, 3)
                && std_(shadow[6], 29, 0) && std_(shadow[7], 29, 1)
                && target(shadow[8], callee + 32, dimensions)
                && ldd(shadow[9], 0, 0) && ldd(shadow[10], 0, 1) && shadow[11] == 0x1e601002u;
        });
        if (!heights) continue;
        if (result) return {};
        result = DesktopMeasuredTitle{owner, font, reactive, *heights};
    }
    return result;
}

struct TitleColorSite {
    uint32_t offset = 0, thread = 0, statics = 0;
    int32_t frame = 0;
};

template<class Getter>
inline std::optional<TitleColorSite> title_color_site(const home_dynamic::Body &body,
    uint32_t owner, Getter is_color_getter) {
    using namespace home_dynamic;
    std::optional<TitleColorSite> site;
    for (size_t i = 2; i + 3 < body.size(); ++i) {
        uint32_t callee = 0;
        if (body[i - 1] != 0xaa0003e1u || !stx(body[i], 29, 1)
            || !frame_slot(body, imm9(body[i])) || !ux(body[i + 1], 26, 0)
            || !ux(body[i + 2], 0, 0) || body[i + 3] != 0x6b16001fu
            || !target(body[i - 2], owner + static_cast<uint32_t>((i - 2) * 4), callee)
            || !is_color_getter(callee)) continue;
        if (site) return {};
        site = TitleColorSite{static_cast<uint32_t>(i * 4), uoff(body[i + 1]),
            uoff(body[i + 2]), imm9(body[i])};
    }
    return site;
}

template<class Read>
inline std::optional<home_dynamic::ColorLayout> title_color_layout(const home_dynamic::Body &body,
    uint32_t owner, Read read) {
    using namespace home_dynamic;
    std::optional<ColorLayout> result;
    for (size_t i = 0; i < body.size(); ++i) {
        uint32_t factory = 0, allocator = 0, header = 0;
        Body stub, nursery;
        if (!target(body[i], owner + static_cast<uint32_t>(i * 4), factory)
            || !read(factory, 3, stub) || !tag(stub, header)
            || (stub[2] & 0xfc000000u) != 0x14000000u
            || !target(stub[2] | 0x80000000u, factory + 8, allocator)
            || !read(allocator, 7, nursery) || nursery[0] != 0xd3482c44u || nursery[1] != 0xd37cec84u
            || (nursery[2] & 0xffc07fffu) != 0xa9401740u || nursery[3] != 0x8b040003u
            || nursery[4] != 0xeb0300bfu || !ux(nursery[6] ^ 0x00400000u, 26, 3)) continue;
        ColorLayout candidate;
        if (!color_fields(body, header, candidate)) continue;
        candidate.top = ((nursery[2] >> 15) & 127) * 8;
        candidate.end = candidate.top + 8;
        if (uoff(nursery[6]) != candidate.top || !candidate.usable()) continue;
        if (result) return {};
        result = candidate;
    }
    return result;
}

struct DesktopTitleColor {
    uint32_t owner = 0;
    TitleColorSite site;
    home_dynamic::ColorLayout layout;
};

inline std::optional<DesktopTitleColor> desktop_title_color_feature(const Code &code, uint32_t owner) {
    using namespace home_dynamic;
    Body builder;
    if (!code.body(owner, builder)) return {};
    const auto site = title_color_site(builder, owner, [&](uint32_t callee) {
        Body getter;
        uint32_t model = 0;
        return code.prefix(callee, 19, getter) && getter[0] == 0xa9bf79fdu
            && getter[1] == 0xaa0f03fdu && ldw(getter[2], 1, 0) && getter[3] == 0x8b1c8000u
            && getter[4] == 0xaa0003e1u && target(getter[5], callee + 20, model)
            && ldw(getter[6], 0, 1) && getter[7] == 0x8b1c8021u && getter[8] == 0x362000c1u
            && (getter[9] & 0xff8003ffu) == 0x91000360u && ux(getter[10], 0, 0)
            && (getter[14] & 0xff8003ffu) == 0x91000360u && ux(getter[15], 0, 0)
            && getter[11] == 0xaa1d03efu && getter[12] == 0xa8c179fdu && getter[13] == 0xd65f03c0u
            && getter[16] == 0xaa1d03efu && getter[17] == 0xa8c179fdu && getter[18] == 0xd65f03c0u;
    });
    if (!site) return {};
    std::optional<DesktopTitleColor> result;
    for (const auto &[raw_color, body] : code.functions()) {
        if (!frame_size(body) || body.size() < 45 || body.size() > 80
            || body[3] != 0xaa0103e0u || !stx(body[4], 29, 1) || !stx(body[5], 29, 2)) continue;
        // withAlpha normalizes four 8-bit channels, saving alpha before the
        // original Color allocation and writing the channels into that result.
        unsigned divisions = 0;
        for (auto word : body) divisions += word == 0x1e611802u;
        if (divisions != 4) continue;
        const auto layout = title_color_layout(body, raw_color, [&](uint32_t va, size_t count, Body &out) {
            return code.prefix(va, count, out);
        });
        if (!layout) continue;
        if (result) return {};
        result = DesktopTitleColor{owner, *site, *layout};
    }
    return result;
}

struct DrawerFontFeature {
    uint32_t owner=0,font=0,height=0;
    int32_t font_widget=0,font_frame=0,font_field=0,height_widget=0,height_frame=0,height_field=0;
};
inline bool title_double_source(const Code& code,uint32_t va,unsigned depth=0) {
    using namespace home_dynamic;
    if(depth>=4)return false;
    Body b;if(!code.body(va,b))return false;
    std::vector<size_t> values;
    for(size_t i=1;i<b.size();++i) {
        if(b[i]!=0xd65f03c0u)continue;
        size_t value=i-1;
        if(i>=3&&b[i-1]==0xa8c179fdu&&b[i-2]==0xaa1d03efu)value=i-3;
        const auto w=b[value];uint32_t callee=0;
        const bool load=(w&0xffe00c1fu)==0xfc400000u||(w&0xffc0001fu)==0xfd400000u
            ||(w&0xff00001fu)==0x5c000000u;
        const bool literal=(w&0xffe01fffu)==0x1e601000u;
        const auto binary=w&0xffe0fc1fu;
        const bool arithmetic=binary==0x1e602800u||binary==0x1e603800u
            ||binary==0x1e600800u||binary==0x1e601800u;
        if(!load&&!literal&&!arithmetic&&!(target(w,va+uint32_t(value*4),callee)
            &&title_double_source(code,callee,depth+1)))return false;
        values.push_back(value);
    }
    return !values.empty()&&passes_return_points(b,values);
}
inline std::optional<DrawerFontFeature> drawer_font_feature(const Code& code,const IconFeature& icon) {
    using namespace home_dynamic;
    Body b;if(!code.body(icon.app,b)||!frame_size(b))return {};
    std::optional<DrawerFontFeature> result;
    for(size_t i=1;i+3<b.size();++i) {
        uint32_t getter=0;
        if(!ldx(b[i],29,0)||!std_(b[i+1],29,0)||!ldw(b[i+2],0,1)
            ||b[i+3]!=0x8b1c8021u||!target(b[i-1],icon.app+uint32_t((i-1)*4),getter)
            ||getter==icon.current||!frame_slot(b,imm9(b[i]))||!frame_slot(b,imm9(b[i+1]))
            ||!field(imm9(b[i+2])))continue;
        const int32_t font_frame=imm9(b[i+1]);
        for(size_t j=3;j+3<b.size();++j) {
            uint32_t height=0;
            if(!ldx(b[j],29,0)||!std_(b[j+1],29,0)||!ldw(b[j+2],0,1)||b[j+3]!=0x8b1c8021u
                ||!ldx(b[j-3],29,2)||!ldd(b[j-2],29,0)||imm9(b[j-2])!=font_frame
                ||imm9(b[j-3])!=imm9(b[j])||!target(b[j-1],icon.app+uint32_t((j-1)*4),height)
                ||height==getter||!frame_slot(b,imm9(b[j]))||!frame_slot(b,imm9(b[j+1]))
                ||!field(imm9(b[j+2])))continue;
            // Both actual callees return unboxed scalar values to the same
            // typed widget/frame chain. No nominal getter name is consulted.
            if(!title_double_source(code,getter)||!title_double_source(code,height))continue;
            if(result)return {};
            result=DrawerFontFeature{icon.app,uint32_t(i*4),uint32_t(j*4),
                imm9(b[i]),font_frame,imm9(b[i+2]),imm9(b[j]),imm9(b[j+1]),imm9(b[j+2])};
        }
    }
    return result;
}
} // namespace home_layout::features
