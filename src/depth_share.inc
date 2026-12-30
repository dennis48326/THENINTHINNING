/* depth_share.inc -- depth buffers as the game has them (part of gfx_d3d11.c).
 *
 * A depth surface is memory of its own, whatever colour surface it is used
 * with, and memory can be read as a texture. MLB 2K5 needs both for the light
 * on its players: it draws them into a colour buffer beside the picture with
 * the picture's own depth buffer, draws their shadow volumes into that
 * buffer's stencil, then draws them again into the picture with the light
 * buffer as one texture and the depth buffer itself as another (linear
 * X8R8G8B8): the low byte of a Z24S8 word is the stencil, so its blue says
 * whether the pixel is in shadow. */

typedef struct {
    uint32_t va, sw, sh;               /* the game's address, the textures' size */
    ID3D11Texture2D          *tex;     /* R24G8, multisampled with MLB_MSAA */
    ID3D11DepthStencilView   *dsv;
    ID3D11ShaderResourceView *zview, *sview;
    ID3D11Texture2D          *word;    /* the words as A8R8G8B8, made when read */
    ID3D11RenderTargetView   *word_rtv;
    ID3D11ShaderResourceView *word_srv;
    uint32_t used;                     /* s_frame of the last draw with it */
    uint32_t stencil_gen;              /* one more for each stencil write or clear */
    uint32_t read_gen, read_frame;     /* what `word` holds */
} Depth;

#define MAX_DEPTHS 32
static Depth s_depths[MAX_DEPTHS];
static ID3D11PixelShader *s_depth_ps;

static void depth_free(Depth *d)
{
    if (d->word_srv) ID3D11ShaderResourceView_Release(d->word_srv);
    if (d->word_rtv) ID3D11RenderTargetView_Release(d->word_rtv);
    if (d->word) ID3D11Texture2D_Release(d->word);
    if (d->sview) ID3D11ShaderResourceView_Release(d->sview);
    if (d->zview) ID3D11ShaderResourceView_Release(d->zview);
    if (d->dsv) ID3D11DepthStencilView_Release(d->dsv);
    if (d->tex) ID3D11Texture2D_Release(d->tex);
    memset(d, 0, sizeof *d);
}

/* The depth buffer at va for surfaces of sw x sh texels; new ones cleared. */
static Depth *depth_for(uint32_t va, uint32_t sw, uint32_t sh)
{
    Depth *d = NULL;
    D3D11_TEXTURE2D_DESC td = {0};
    D3D11_SHADER_RESOURCE_VIEW_DESC sv = {0};
    D3D11_DEPTH_STENCIL_VIEW_DESC dv = {0};
    HRESULT hr;
    for (int i = 0; i < MAX_DEPTHS; i++)
        if (s_depths[i].tex && s_depths[i].va == va && s_depths[i].sw == sw && s_depths[i].sh == sh) {
            s_depths[i].used = s_frame;
            return &s_depths[i];
        }
    for (int i = 0; i < MAX_DEPTHS; i++) {
        if (!s_depths[i].tex) { d = &s_depths[i]; break; }
        if (!d || s_depths[i].used < d->used) d = &s_depths[i];
    }
    if (d->tex) {                      /* all taken: the one unused longest */
        for (int i = 0; i < s_ntargets; i++)
            if (s_targets[i].dsv == d->dsv) s_targets[i].dsv = NULL;
        depth_free(d);
        bound_forget();
    }
    d->va = va; d->sw = sw; d->sh = sh; d->used = s_frame; d->stencil_gen = 1;
    td.Width = sw; td.Height = sh; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R24G8_TYPELESS;
    td.SampleDesc.Count = s_msaa > 1 ? s_msaa : 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture2D(s_dev, &td, NULL, &d->tex);
    if (FAILED(hr)) fatal("depth target", hr);
    dv.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dv.ViewDimension = s_msaa > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
    hr = ID3D11Device_CreateDepthStencilView(s_dev, (ID3D11Resource *)d->tex, &dv, &d->dsv);
    if (FAILED(hr)) fatal("depth view", hr);
    sv.ViewDimension = s_msaa > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
    if (s_msaa <= 1) sv.Texture2D.MipLevels = 1;
    sv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)d->tex, &sv, &d->zview);
    sv.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
    ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)d->tex, &sv, &d->sview);
    ID3D11DeviceContext_ClearDepthStencilView(s_ctx, d->dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    return d;
}

static ID3D11Texture2D *depth_texture(ID3D11DepthStencilView *dsv)
{
    for (int i = 0; i < MAX_DEPTHS; i++)
        if (dsv && s_depths[i].dsv == dsv) return s_depths[i].tex;
    return NULL;
}

static void depths_drop(void)
{
    for (int i = 0; i < MAX_DEPTHS; i++)
        depth_free(&s_depths[i]);
    for (int i = 0; i < s_ntargets; i++)
        s_targets[i].dsv = NULL;
    bound_forget();
}

/* A linear 32-bit texture whose memory is a depth buffer drawn with lately. */
static Depth *depth_by_texture(const Nv2aTexture *t)
{
    Depth *best = NULL;
    if (t->normalized || t->volume || t->cube)
        return NULL;
    for (int i = 0; i < MAX_DEPTHS; i++) {
        Depth *d = &s_depths[i];
        if (d->tex && d->va && d->va == t->offset && d->sw == t->width * s_scale && d->sh == t->height * s_scale
                && s_frame - d->used < 2 && (!best || d->used > best->used))
            best = d;
    }
    return best;
}

static const char k_depth_hlsl[] =
"#if MS\n"
"Texture2DMS<float> Z : register(t0); Texture2DMS<uint2> S : register(t1);\n"
"#define AT(T, p) T.Load(p, 0)\n"
"#else\n"
"Texture2D<float> Z : register(t0); Texture2D<uint2> S : register(t1);\n"
"#define AT(T, p) T.Load(int3(p, 0))\n"
"#endif\n"
"float4 main(float4 pos : SV_Position) : SV_Target {\n"
"  int2 p = int2(pos.xy);\n"
"  uint z = (uint)(AT(Z, p) * 16777215.0 + 0.5), s = AT(S, p).g;\n"
"  return float4((z >> 8) & 255, z & 255, s, (z >> 16) & 255) / 255.0;\n"
"}\n";

/* Before a draw that reads a depth buffer: its words as a picture. Made again
 * in each frame, and when the stencil was written since. (Depth alone written
 * since is not looked for: the players' own second pass writes the depth it
 * reads beside, draw by draw.) */
static void depth_make_readable(Depth *d)
{
    D3D11_VIEWPORT vp = {0, 0, (float)d->sw, (float)d->sh, 0, 1};
    ID3D11ShaderResourceView *in[2] = {d->zview, d->sview}, *none[2] = {NULL, NULL};
    if (d->word && d->read_gen == d->stencil_gen && d->read_frame == s_frame)
        return;
    if (!s_depth_ps) {
        D3D_SHADER_MACRO ms[2] = {{"MS", s_msaa > 1 ? "1" : "0"}, {NULL, NULL}};
        ID3DBlob *code = NULL, *err = NULL;
        HRESULT hr = D3DCompile(k_depth_hlsl, sizeof k_depth_hlsl - 1, "depth", ms, NULL, "main", "ps_5_0",
                                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
        if (FAILED(hr)) {
            fprintf(stderr, "[GFX] depth shader: %s\n", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
            fatal("depth shader", hr);
        }
        if (err) ID3D10Blob_Release(err);
        ID3D11Device_CreatePixelShader(s_dev, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code), NULL,
                                       &s_depth_ps);
        ID3D10Blob_Release(code);
        fprintf(stderr, "[GFX] depth buffer %08X is read as a texture\n", d->va);
    }
    if (!d->word) {
        D3D11_TEXTURE2D_DESC td = {0};
        HRESULT hr;
        td.Width = d->sw; td.Height = d->sh; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        hr = ID3D11Device_CreateTexture2D(s_dev, &td, NULL, &d->word);
        if (FAILED(hr)) fatal("depth copy", hr);
        ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)d->word, NULL, &d->word_rtv);
        ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)d->word, NULL, &d->word_srv);
    }
    gt_before();
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 2, none);
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &d->word_rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &vp);
    ID3D11DeviceContext_OMSetBlendState(s_ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(s_ctx, NULL, 0);
    ID3D11DeviceContext_RSSetState(s_ctx, NULL);
    ID3D11DeviceContext_IASetInputLayout(s_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(s_ctx, s_blit_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_ctx, s_depth_ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 2, in);
    ID3D11DeviceContext_Draw(s_ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 2, none);
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
    gt_after_kind('Z', d->va);
    bound_forget();
    d->read_gen = d->stencil_gen;
    d->read_frame = s_frame;
}

/* What a draw does to the depth buffer it is made with. */
static void depth_note_draw(ID3D11DepthStencilView *dsv, const Nv2aRenderState *rs)
{
    const uint32_t keep = 0x1E00;
    if (!dsv || !rs->stencil_enable || !(rs->stencil_write_mask & 0xFF)
            || (rs->stencil_fail == keep && rs->stencil_zfail == keep && rs->stencil_zpass == keep))
        return;
    for (int i = 0; i < MAX_DEPTHS; i++)
        if (s_depths[i].dsv == dsv) { s_depths[i].stencil_gen++; return; }
}

static void depth_note_clear(ID3D11DepthStencilView *dsv)
{
    for (int i = 0; i < MAX_DEPTHS; i++)
        if (dsv && s_depths[i].dsv == dsv) s_depths[i].stencil_gen++;
}
