# Toán Học Động Lực Học và Trường Hút trong Scratch Pad (Mathematical Kinematics in Scratch Pad)

Tài liệu này cung cấp công thức giải tích và mã nguồn thuật toán hoàn chỉnh cho bài toán mô phỏng chuyển động hạt dẻo đàn hồi và xé rách đám mây điểm (Point Cloud Shell Tearing).

---

## 1. Bài Toán Kéo Giãn Sừng Từ Tính (Magnetic Horns Deformation)

### A. Mô Hình Vật Lý Cốt Lõi
Thay vì gắn cứng hạt vào điểm hút, chuyển động của hạt tuân theo hệ phương trình vi phân dao động lò xo có giảm chấn (Damped Harmonic Oscillator):

$$\vec{F}_{\text{net}} = \vec{F}_{\text{spring}} + \vec{F}_{\text{damping}}$$
$$m \cdot \vec{a} = K \cdot (\vec{P}_{\text{target}} - \vec{P}) - D \cdot \vec{V}$$

Trong đó:
- $K$: Độ cứng lò xo (Spring Stiffness).
- $D$: Hệ số giảm chấn (Damping Factor).
- $\vec{P}_{\text{target}}$: Vị trí mục tiêu đàn hồi do các điểm hút kéo ra.

### B. Tỷ Lệ Giảm Chấn Tới Hạn (Critical Damping Proof)
Để hạt tiến về điểm mục tiêu nhanh nhất mà **hoàn toàn không bị dao động rung lắc (No Overshoot / No Jittering)**, phương trình đặc trưng của hệ dao động phải có nghiệm kép:
$$\lambda^2 + D \lambda + K = 0 \implies \Delta = D^2 - 4K = 0 \implies D_{\text{crit}} = 2\sqrt{K}$$
- **Quy tắc thực nghiệm:** Khi thiết lập các slider trên Emitter Stack, nếu đặt $K = 100.0$, hệ số giảm chấn lý tưởng bắt buộc phải nằm quanh ngưỡng $D \approx 2\sqrt{100} = 20.0$.

---

## 2. Thuật Toán Lọc Vùng Ảnh Hưởng Bằng Dot-Alignment Falloff

Để tạo ra 3 chiếc sừng nhọn uốn lượn riêng biệt từ một quả cầu đặc:

### A. Giữ Tọa Độ Gốc Bất Biến (Immutable Rest State)
- Tại `Particle Spawn`:
  - `Particles.HomePosition = Particles.Position`
  - `Particles.HomeNormal = normalize(Particles.Position - Center)`
- **Tại sao bắt buộc:** Nếu so sánh góc với vị trí tức thời $\vec{P}$, khi hạt đã bay ra xa, góc nhìn bị biến dạng liên tục khiến dải hạt bị đứt gãy hỗn loạn. Tính toán trên `HomeNormal` giữ cho chân sừng bám chắc vĩnh viễn trên vỏ cầu.

### B. Hàm Tính Trọng Số Hút (Attractor Weight Function)
Với mỗi điểm hút $\vec{A}_i$:
1. Tính mức độ thẳng hàng qua tích vô hướng (Dot Product):
   $$\text{alignment} = \vec{N}_{\text{home}} \cdot \frac{\vec{A}_i}{\lVert \vec{A}_i \rVert}$$
2. Cắt lọc góc mở bằng hàm nội suy Hermite mượt mà (`smoothstep`):
   $$\text{region} = \text{smoothstep}(\text{CosOuter}, \text{CosInner}, \text{alignment})$$
3. Tạo đỉnh sừng nhọn bằng hàm lũy thừa (`power`):
   $$\text{weight} = (\text{saturate}(\text{region}))^{\text{Sharpness}}$$
4. Độ dời mục tiêu:
   $$\vec{\Delta}_i = \text{Pull} \cdot \text{weight} \cdot (\vec{A}_i - \vec{P}_{\text{home}})$$

---

## 3. Mã Nguồn HLSL Hoàn Chỉnh Trong Scratch Pad

Đoạn mã giải tích có thể đưa trực tiếp vào node `Custom HLSL` của Scratch Pad:

```hlsl
// =========================================================================
// Inputs:
//   float3 HomePos, HomeNorm, CurrentPos, CurrentVel
//   float3 AttractorPos[3]
//   float  CosOuter, CosInner, Sharpness, PullAmount
//   float  SpringK, DampingD, DeltaTime
// Outputs:
//   float3 OutNewPos, OutNewVel
//   float  OutStretch
// =========================================================================

float3 totalOffset = float3(0.0, 0.0, 0.0);

// 1. Duyệt qua 3 điểm hút đa trục
[unroll]
for (int i = 0; i < 3; ++i)
{
    float3 toAnchor = AttractorPos[i];
    float anchorLen = length(toAnchor);
    float3 anchorDir = (anchorLen > 0.0001f) ? (toAnchor / anchorLen) : float3(0, 0, 1);
    
    // Tính mức độ thẳng hàng giữa pháp tuyến gốc và hướng điểm hút
    float alignment = dot(HomeNorm, anchorDir);
    
    // Lọc vùng ảnh hưởng hình nón mượt mà
    float region = smoothstep(CosOuter, CosInner, alignment);
    float weight = pow(saturate(region), Sharpness);
    
    // Cộng dồn độ dời kéo về điểm hút
    totalOffset += PullAmount * weight * (toAnchor - HomePos);
}

// 2. Xác định vị trí mục tiêu
float3 targetPos = HomePos + totalOffset;

// 3. Tính toán gia tốc lò xo vi phân
float3 springForce = SpringK * (targetPos - CurrentPos);
float3 dampingForce = -DampingD * CurrentVel;
float3 acceleration = springForce + dampingForce;

// 4. Tích phân Euler bán ẩn với DeltaTime kẹp an toàn
float dt = min(DeltaTime, 1.0f / 30.0f);
float3 newVelocity = CurrentVel + acceleration * dt;
float3 newPosition = CurrentPos + newVelocity * dt;

// 5. Xuất kết quả
OutNewPos = newPosition;
OutNewVel = newVelocity;
OutStretch = length(newPosition - HomePos);
```
