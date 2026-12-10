# 06. Literature Review & Verified Bibliography

> **Scope:** Key peer-reviewed papers spanning smartphone LFA quantification, turbid-medium Kubelka–Munk/Saunderson optics, camera ISP & color constancy, root-polynomial color correction, flash/no-flash ambient subtraction, and glare physics.

---

## 1. Comparative Matrix of Approaches in the Literature

| Approach / Paper | Hardware Required | Handles Ambient Light? | Handles Cross-Phone ISP / Tone Curve? | Handles Glare & Blur? | Typical Reported Field Accuracy | Main Limitation |
| :--- | :--- | :---: | :---: | :---: | :--- | :--- |
| **3D-Printed Darkbox + Internal LED** (Mudanyali et al. 2012; Ozcan group) | Custom clip-on darkbox per phone model | **Yes** (blocked physically) | Partial (fixed LED, still needs exposure/WB lock) | Yes (diffused / off-axis) | Excellent (CV ~3–5%) | Requires phone-specific hardware attachment; breaks "any phone anywhere". |
| **Chromaticity + Ambient Reference Card** (Shen et al. 2012; Yetisen et al. 2014) | Printed color/gray reference card | **Good** (chromaticity + card normalization) | **Partial** (linear/sRGB assumptions; sensitive to S-curves & CCMs) | No MTF / glare witness | Good for pH/urinalysis (CV ~5–10%) | Standard RGB/chromaticity without CRF linearization & KM saturates on dark LFA bands. |
| **Locked-RAW Flash / No-Flash Subtraction + 45° Tilt** (Nixon et al. 2020) | None (native RAW app + grey flat-field card) | **Excellent** (ambient mathematically subtracted) | **Excellent** (12-bit linear RAW bypasses ISP) | Avoids glare via 45° tilt | $\Delta E_{00} < 2$ across phones & lights | Requires native DNG RAW + locked AE + $45^\circ$ angle + grey-card flat-fielding; fails in WebRTC/JPEG. |
| **Kubelka–Munk Reflectance Readers** (Khlebtsov; Parolo et al. 2020; Gasperino et al. 2018) | Benchtop reader or calibrated imaging | Only if calibrated | N/A (linear scientific sensor) | Controlled optics | Gold-standard linearity across >2 logs | Rarely paired properly with consumer smartphone CRF + CCM inversion. |
| **Black-Box Deep Learning / CNN** (Recent 2021–2025 mobile LFA papers) | None | Trained over augmented lights | Trained over subset of phones | Implicit only | High in-distribution; fragile out-of-distribution | Opaque; no physical diagnostics; fails silently on unseen phone ISPs, wet strips, or glare. |
| **Proposed Adjacent Label + PCHIP CRF + Finlayson Root-Poly + Saunderson/KM (This Research)** | **Die-cut matte label sticker ($<\$0.02$)** | **Excellent** (chromatic swatches + optional witness) | **Excellent** (per-frame PCHIP CRF + 3×6 Root-Poly CCM) | **Explicit** (Matte/Gloss witness + 5° MTF gate + flare subtraction) | **Simulated RMSE 2.2–4.9% across 45 contexts** | Requires careful OBA-free matte printing + one-time per-lot spectrophotometer measurement. |

---

## 2. Annotated Core Bibliography

### A. Smartphone Colorimetric & LFA Quantification
1. **Shen, L., Hagen, J. A., & Papautsky, I. (2012).** *"Point-of-care colorimetric detection with a smartphone."* **Lab on a Chip**, 12(21), 4240–4243. DOI: `10.1039/c2lc40741h`
   - Seminal demonstration of ambient-light-compensated smartphone colorimetry using chromaticity coordinates and reference calibration across sunlight, fluorescent, and LED illumination.
2. **Mudanyali, O., Dimitrov, S., Sikora, U., Padmanabhan, S., Navruz, I., & Ozcan, A. (2012).** *"Integrated rapid-diagnostic-test reader platform on a cellphone."* **Lab on a Chip**, 12(15), 2678–2686. DOI: `10.1039/c2lc40235a`
   - Foundational smartphone LFA reader architecture demonstrating quantitative reflectance/transmission RDT readout via an optomechanical attachment.
3. **Yetisen, A. K., Martinez-Hurtado, J. L., Garcia-Melendrez, A., da Cruz Vasconcelos, F., & Lowe, C. R. (2014).** *"A smartphone algorithm with inter-phone repeatability for the analysis of colorimetric tests."* **Sensors and Actuators B: Chemical**, 196, 156–160. DOI: `10.1016/j.snb.2014.01.077`
   - Explicitly tackles **inter-phone repeatability** across different smartphone hardware using reference normalization and color-space transforms.
4. **Foysal, K. H., Seo, S. E., Kim, M. J., Kwon, O. S., & Chong, J. W. (2019).** *"Analyte Quantity Detection from Lateral Flow Assay Using a Smartphone."* **Sensors**, 19(21), 4812.
   - Evaluates attachment-free smartphone LFA quantification under diverse ambient lighting conditions, benchmarking against Ruppert et al. and Carrio et al.
5. **Ruppert, C., Phogat, N., Laufer, S., Kohl, M., & Deigner, H.-P. (2019).** *"A smartphone readout system for gold nanoparticle-based lateral flow assays: Application to monitoring of digoxigenin."* **Microchimica Acta**, 186, 119.
   - Practical study of gold-nanoparticle LFA quantification on smartphones, illustrating green-channel contrast and calibration curves.
6. **Nixon, M., Outlaw, F., & Leung, T. S. (2020).** *"Accurate device-independent colorimetric measurements using smartphones."* **PLOS ONE**, 15(3), e0230561. DOI: `10.1371/journal.pone.0230561`
   - Rigorous physics benchmark of **flash/no-flash ambient subtraction** in RAW format, intensity non-uniformity correction (INUC) via grey card, $45^\circ$ glare-avoidance geometry, and device-independent CIE XYZ conversion. Essential reference for understanding what flash/no-flash actually requires to succeed!

### B. LFA Membrane Optics, Nanoparticles & Radiative Transfer
7. **Kubelka, P., & Munk, F. (1931).** *"Ein Beitrag zur Optik der Farbanstriche."* **Zeitschrift für technische Physik**, 12, 593–601. (And Kubelka, P., 1948, *JOSA* 38(5), 448–457.)
   - Original two-flux radiative transfer theory for turbid scattering/absorbing layers giving $F(R_\infty) = (1-R_\infty)^2/(2R_\infty) = K/S$.
8. **Saunderson, J. L. (1942).** *"Calculation of the color of pigmented plastics."* **Journal of the Optical Society of America (JOSA)**, 32(12), 727–736.
   - Derives the boundary Fresnel reflection correction ($k_1, k_2$) connecting internal diffuse reflectance $R_\infty$ to externally measured reflectance $R_m$. Essential to prevent dark-line KM saturation.
9. **Parolo, C., Sena-Torralba, A., Bergua, J. F., Calucho, E., Fuentes-Chust, C., Hu, L., Rivas, L., Álvarez-Diduk, R., Nguyen, E. P., Cinti, S., Quesada-González, D., & Merkoçi, A. (2020).** *"Tutorial: design and fabrication of nanoparticle-based lateral-flow immunoassays."* **Nature Protocols**, 15, 3788–3816. DOI: `10.1038/s41596-020-0357-x`
   - Comprehensive modern tutorial covering nitrocellulose pore optics, gold nanoparticle optical properties, conjugate selection, and quantitative strip readout best practices.
10. **Gasperino, D., Baughman, T., Hsieh, H. V., Bell, D., & Weigl, B. H. (2018).** *"Improving Lateral Flow Assay Performance Using Computational Modeling."* **Annual Review of Analytical Chemistry**, 11, 219–244.
    - Reviews coupled fluid-transport, binding kinetics, and optical detection physics in quantitative LFAs.

### C. Camera Radiometry, Color Science & Reflection Physics
11. **Finlayson, G. D., Mackiewicz, M., & Hurlbert, A. (2015).** *"Color Correction Using Root-Polynomial Regression."* **IEEE Transactions on Image Processing**, 24(5), 1460–1470. DOI: `10.1109/TIP.2015.2405336`
    - Proves that degree-$k$ root-polynomial color correction maintains strict exposure invariance (homogeneity of degree 1) while dramatically outperforming $3\times 3$ linear CCMs across illuminant and sensor variations.
12. **Grossberg, M. D., & Nayar, S. K. (2003).** *"What is the Space of Camera Response Functions?"* **IEEE CVPR 2003**, Vol. 2, pp. 602–609.
    - Establishes the DoRF / Empirical Model of Response (EMoR), quantifying real-world nonlinear tone curves across consumer cameras.
13. **Jiang, J., Liu, D., Gu, J., & Süsstrunk, S. (2013).** *"What is the Space of Spectral Sensitivity Functions for Digital Color Cameras?"* **IEEE WACV 2013**, pp. 168–179.
    - Measures 28 digital cameras and proves that physical Bayer sensor spectral sensitivities occupy a remarkably low-dimensional convex subspace.
14. **Karaimer, H. C., & Brown, M. S. (2016).** *"A Software Platform for Manipulating the Camera Imaging Pipeline."* **ECCV 2016**, pp. 429–444.
    - Clean architectural breakdown of the exact sequential stages inside a modern smartphone ISP (demosaic → AWB → CCT-CCM → nonlinear tone curve → sharpening → JPEG).
15. **Shafer, S. A. (1985).** *"Using Color to Separate Reflection Components."* **Color Research & Application**, 10(4), 210–218.
    - Introduces the **Dichromatic Reflection Model**, separating dielectric surface reflections into diffuse body reflection and illuminant-colored specular glare.

---

*Return to overview: [README.md](README.md)*
