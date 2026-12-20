# Kiến Trúc Niagara Data Interfaces trong UE 5.8 (Data Interfaces Architecture)

## 1. Bản Chất của Niagara Data Interface (NDI)

Trong Unreal Engine, hạt Niagara chạy trong một môi trường cách ly (Simulation Sandbox). Để hạt có thể "nhìn thấy", đọc dữ liệu hoặc tương tác với thế giới bên ngoài (Mesh của nhân vật, Texture, Âm thanh, Đường ống Gameplay), Engine sử dụng cơ chế **Niagara Data Interface (NDI)**.

- **Kế thừa C++ Cốt Lõi:**
  Mọi Data Interface đều kế thừa từ lớp cơ sở `UNiagaraDataInterface` (được khai báo trong `NiagaraDataInterface.h`).
- **Nhiệm Vụ Kép (Dual-Pipeline Bridge):**
  Một NDI hoàn chỉnh thường bao gồm hai tầng cài đặt:
  1. **Cài đặt CPU (`UNiagaraDataInterface::...`):** Cung cấp các hàm logic chạy trên CPU (truy vấn xương Skeletal Mesh, raycast vật lý, đọc buffer âm thanh).
  2. **Cài đặt GPU (`FNiagaraDataInterfaceGeneratedFunction` & HLSL Shaders):** Cung cấp mã nguồn shader USF/USH tương ứng để GPU Compute Shader có thể đọc trực tiếp các bộ đệm GPU (SRV - Shader Resource Views, Textures, Buffers) mà không cần hỏi CPU.

---

## 2. Bảng Phân Loại Quyền Đọc/Ghi và Nền Tảng Hỗ Trợ

Không phải Data Interface nào cũng hỗ trợ cả CPU và GPU hoặc hỗ trợ ghi dữ liệu. Dưới đây là ma trận phân loại chính thức:

| Nhóm Data Interface | Lớp C++ Tiêu Biểu | Đọc (Read) | Ghi (Write) | Hỗ Trợ CPU | Hỗ Trợ GPU |
|---|---|---|---|---|---|
| **Skeletal Mesh** | `UNiagaraDataInterfaceSkeletalMesh` | Có | Không | Có | Có |
| **Static Mesh** | `UNiagaraDataInterfaceStaticMesh` | Có | Không | Có | Có |
| **Texture 2D** | `UNiagaraDataInterfaceTexture` | Có | Không | Có | Có |
| **Render Target 2D** | `UNiagaraDataInterfaceRenderTarget2D` | Có | **Có** | Không | **Chỉ GPU** |
| **Sparse Volume Texture** | `UNiagaraDataInterfaceSparseVolumeTexture` | Có | Không | Có | Có |
| **Audio Spectrum** | `UNiagaraDataInterfaceAudioSpectrum` | Có | Không | **Chỉ CPU** | Không |
| **Collision Query** | `UNiagaraDataInterfaceCollisionQuery` | Có | Không | Có | Có |
| **Neighbor Grid 3D** | `UNiagaraDataInterfaceNeighborGrid3D` | Có | **Có** | Không | **Chỉ GPU** |
| **Data Channel Read**| `UNiagaraDataInterfaceDataChannelRead` | Có | Không | Có | Có |
| **Data Channel Write**| `UNiagaraDataInterfaceDataChannelWrite`| Không | **Có** | Có | Có |

---

## 3. Vòng Đời và Phạm Vi Của Data Interface (Scopes)

Khi tạo một Data Interface, nó có thể thuộc một trong ba phạm vi:
1. **`System / Emitter Scope`:** Dữ liệu dùng chung cho toàn bộ các hạt trong emitter (ví dụ: cùng đọc 1 mesh nhân vật). Đây là cấu hình tối ưu nhất.
2. **`User Parameter Scope`:** Cho phép phơi bày ra ngoài để Blueprint gán tham chiếu Actor/Texture động thời gian thực (`User.SkeletalMesh`, `User.TargetTexture`).
3. **`Per-Particle Scope` (Rất hiếm):** Mỗi hạt giữ một tham chiếu riêng (rất tốn kém, cần tránh dùng).
