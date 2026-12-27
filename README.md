# E-Ruler: ปลั๊กอินเช็คมิกซ์เทียบกับเพลง Ref (VST3)

## สร้างไฟล์ปลั๊กอินบน Windows (ครั้งแรก)
1. ติดตั้ง Visual Studio Community (ฟรี) เลือก **Desktop development with C++**
2. แตก zip ไว้ในโฟลเดอร์ที่ path สั้น เช่น `C:\MixCheck`
3. ดับเบิลคลิก `build.bat` (ต้องต่ออินเทอร์เน็ต ระบบจะดาวน์โหลด JUCE เอง รอบแรกใช้เวลาหลายนาที)
4. คัดลอกโฟลเดอร์ `build\MixCheck_artefacts\Release\VST3\E-Ruler.vst3` ไปที่ `C:\Program Files\Common Files\VST3`
5. ใน Ableton: Preferences > Plug-Ins > เปิด VST3 System Folders แล้วกด Rescan

ทางเลือกไม่ต้องลงโปรแกรม: อัปโหลดทุกไฟล์ (รวมโฟลเดอร์ `.github`) ขึ้น GitHub repository
แล้วดาวน์โหลด `MixCheck-Windows-VST3` จากแท็บ Actions

## วิธีใช้ (v2.1)
1. ใส่ E-Ruler บน Master เป็นตัวท้ายสุด แล้วลากไฟล์ Ref มาวาง
2. กด Play อย่างน้อย 10 วินาที ปุ่ม MATCH จะพร้อมใช้
3. กด MATCH: มีผลกับ TONAL และ LOUDNESS (ลากปุ่มหมุน 0-200%, คลิกเพื่อเปิด/ปิด) ส่วน CLEAN คลิกเปิด/ปิด
4. CLARITY: ลากจุด EQ (ซ้าย-ขวา = ความถี่, ขึ้น-ลง = ระดับตัด), ลูกกลิ้งเมาส์ = ความกว้าง Q, สไลเดอร์ = ความไว, ไม้กายสิทธิ์ = หาจุดอัตโนมัติ
5. STEREO: ดูรูปคลื่นซ้าย-ขวาเทียบ Ref แล้วปรับ Width
6. DYNAMICS: GLUE บีบให้แน่น, PUNCH ดึงหัวเสียงคืน

- กดตัว **E** ที่โลโก้เพื่อเปลี่ยนธีมสี
- ถ้าเคยติดตั้ง REF-MATCH.vst3 หรือ MixCheck.vst3 ให้ลบออกก่อน

## ข้อจำกัด
- MATCH เป็นค่าประมาณ และการดันความดังมาก ๆ ทำให้เสียงบี้ได้ (Limiter เพดาน -1 dBFS)
- Auto-Detect เป็นจุดเริ่มต้น ควรฟังยืนยันเอง
- JUCE มีเงื่อนไขไลเซนส์ ตรวจที่ juce.com ก่อนแจกจ่ายหรือขาย
