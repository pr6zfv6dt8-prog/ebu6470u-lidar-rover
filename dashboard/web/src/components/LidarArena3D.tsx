import React, { useEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';
import {
  ARENA_M,
  CELL_M,
  Camera3DPreset,
  MAP_H,
  MAP_OX,
  MAP_OY,
  MAP_RES,
  MAP_W,
  cellToWorld,
  roverStore,
  useRoverUi,
} from '../store/roverStore';

const MAX_RAYS = 120;
const MAX_HITS = 1300;
const MAX_PATH_PTS = 300;
const MAX_TRAIL_PTS = 1600;
const SLAM_WALL_HEIGHT = 0.30;
const TRUTH_WALL_HEIGHT = 0.34;
const TRUTH_WALL_THICK = 0.046;
const LIDAR_HEIGHT = 0.162;

function createArenaFloorTexture(): THREE.CanvasTexture {
  const size = 1024;
  const canvas = document.createElement('canvas');
  canvas.width = size;
  canvas.height = size;
  const ctx = canvas.getContext('2d')!;

  // Deep brushed carbon-slate floor
  const bg = ctx.createRadialGradient(size * 0.5, size * 0.5, 60, size * 0.5, size * 0.5, size * 0.72);
  bg.addColorStop(0, '#0c1628');
  bg.addColorStop(1, '#070c17');
  ctx.fillStyle = bg;
  ctx.fillRect(0, 0, size, size);

  const cellPx = size / 5;

  // Fine precision sub-grid (5 sub-divisions per 0.70m cell = 14cm A* nav grid!)
  ctx.strokeStyle = 'rgba(56, 189, 248, 0.09)';
  ctx.lineWidth = 1;
  const sub = size / 25;
  for (let i = 1; i < 25; i++) {
    const p = i * sub;
    ctx.beginPath();
    ctx.moveTo(p, 0);
    ctx.lineTo(p, size);
    ctx.moveTo(0, p);
    ctx.lineTo(size, p);
    ctx.stroke();
  }

  // Primary 5x5 cell borders
  ctx.strokeStyle = 'rgba(56, 189, 248, 0.36)';
  ctx.lineWidth = 2.5;
  for (let i = 0; i <= 5; i++) {
    const p = i * cellPx;
    ctx.beginPath();
    ctx.moveTo(p, 0);
    ctx.lineTo(p, size);
    ctx.moveTo(0, p);
    ctx.lineTo(size, p);
    ctx.stroke();
  }

  // Cell coordinate plaques (x, y): (0,0) bottom-left .. (4,4) top-right (+X East, +Y North)
  for (let cyIdx = 0; cyIdx < 5; cyIdx++) {
    for (let cxIdx = 0; cxIdx < 5; cxIdx++) {
      const x0 = cxIdx * cellPx;
      const y0 = (4 - cyIdx) * cellPx;
      const cx = x0 + cellPx * 0.5;
      const cy = y0 + cellPx * 0.5;

      // Reticle ring + cross
      ctx.strokeStyle = 'rgba(56, 189, 248, 0.20)';
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.arc(cx, cy, 14, 0, Math.PI * 2);
      ctx.moveTo(cx - 22, cy);
      ctx.lineTo(cx + 22, cy);
      ctx.moveTo(cx, cy - 22);
      ctx.lineTo(cx, cy + 22);
      ctx.stroke();

      ctx.fillStyle = 'rgba(148, 163, 184, 0.65)';
      ctx.font = 'bold 24px ui-monospace, Consolas, monospace';
      ctx.fillText(`(${cxIdx},${cyIdx})`, x0 + 16, y0 + 34);

      const [wx, wy] = cellToWorld(cxIdx, cyIdx);
      ctx.fillStyle = 'rgba(100, 116, 139, 0.48)';
      ctx.font = '16px ui-monospace, Consolas, monospace';
      ctx.fillText(`${wx.toFixed(2)},${wy.toFixed(2)}m`, x0 + 16, y0 + cellPx - 16);
    }
  }

  // Compass direction markers on arena floor edges (+Y North top, +X East right)
  ctx.fillStyle = 'rgba(52, 211, 153, 0.85)';
  ctx.font = 'bold 26px ui-monospace, Consolas, monospace';
  ctx.textAlign = 'center';
  ctx.fillText('▲ +Y 北 (N)', size * 0.5, 30);
  ctx.fillStyle = 'rgba(56, 189, 248, 0.85)';
  ctx.textAlign = 'right';
  ctx.fillText('+X 东 (E) ▶', size - 16, size - 14);
  ctx.textAlign = 'left';

  const tex = new THREE.CanvasTexture(canvas);
  tex.anisotropy = 8;
  tex.needsUpdate = true;
  return tex;
}

function createGlowSpriteTexture(): THREE.CanvasTexture {
  const size = 64;
  const c = document.createElement('canvas');
  c.width = size;
  c.height = size;
  const ctx = c.getContext('2d')!;
  const g = ctx.createRadialGradient(size / 2, size / 2, 1.5, size / 2, size / 2, size / 2);
  g.addColorStop(0, 'rgba(255, 255, 255, 1)');
  g.addColorStop(0.32, 'rgba(103, 232, 249, 0.92)');
  g.addColorStop(1, 'rgba(34, 211, 238, 0)');
  ctx.fillStyle = g;
  ctx.fillRect(0, 0, size, size);
  const tex = new THREE.CanvasTexture(c);
  tex.needsUpdate = true;
  return tex;
}

/** Build a precision multi-part 3D model of the NUCLEO-F446RE + RPLIDAR differential-drive rover */
function buildDetailedRoverModel() {
  const root = new THREE.Group();

  const darkAlloy = new THREE.MeshStandardMaterial({
    color: 0x162032,
    metalness: 0.78,
    roughness: 0.26,
  });
  const silverMetal = new THREE.MeshStandardMaterial({
    color: 0xcbd5e1,
    metalness: 0.88,
    roughness: 0.2,
  });
  const brassMat = new THREE.MeshStandardMaterial({
    color: 0xeab308,
    metalness: 0.85,
    roughness: 0.22,
  });
  const pcbBlueMat = new THREE.MeshStandardMaterial({
    color: 0x1d4ed8,
    metalness: 0.25,
    roughness: 0.45,
  });
  const tyreRubber = new THREE.MeshStandardMaterial({
    color: 0x0f172a,
    metalness: 0.1,
    roughness: 0.88,
  });
  const cyanGlowMat = new THREE.MeshStandardMaterial({
    color: 0x22d3ee,
    emissive: 0x06b6d4,
    emissiveIntensity: 1.2,
    roughness: 0.2,
  });

  // 1. Lower Anodized Aluminum Chassis Deck + Chamfered Bumper
  const lowerDeck = new THREE.Mesh(new THREE.CylinderGeometry(0.108, 0.104, 0.014, 36), darkAlloy);
  lowerDeck.position.y = 0.028;
  lowerDeck.castShadow = true;
  lowerDeck.receiveShadow = true;
  root.add(lowerDeck);

  // Chassis underglow neon ring
  const underGlow = new THREE.Mesh(
    new THREE.RingGeometry(0.088, 0.109, 36),
    new THREE.MeshBasicMaterial({
      color: 0x22d3ee,
      side: THREE.DoubleSide,
      transparent: true,
      opacity: 0.45,
    })
  );
  underGlow.rotation.x = -Math.PI / 2;
  underGlow.position.y = 0.003;
  root.add(underGlow);

  // Front curved bumper guard arc
  const frontBumper = new THREE.Mesh(
    new THREE.TorusGeometry(0.111, 0.0055, 12, 28, Math.PI * 0.85),
    cyanGlowMat
  );
  frontBumper.rotation.x = Math.PI / 2;
  frontBumper.rotation.z = -Math.PI * 0.425;
  frontBumper.position.y = 0.031;
  root.add(frontBumper);

  // Rear status LED light-bar
  const tailLedMat = new THREE.MeshStandardMaterial({
    color: 0x10b981,
    emissive: 0x10b981,
    emissiveIntensity: 1.4,
  });
  const tailBar = new THREE.Mesh(new THREE.BoxGeometry(0.008, 0.008, 0.068), tailLedMat);
  tailBar.position.set(-0.102, 0.038, 0);
  root.add(tailBar);

  // 2. Motor Housings & 6-Spoke Alloy Wheels
  const motorGeo = new THREE.CylinderGeometry(0.016, 0.016, 0.048, 16);
  motorGeo.rotateX(Math.PI / 2);
  const leftMotor = new THREE.Mesh(motorGeo, silverMetal);
  leftMotor.position.set(0, 0.034, -0.056);
  const rightMotor = new THREE.Mesh(motorGeo, silverMetal);
  rightMotor.position.set(0, 0.034, 0.056);
  root.add(leftMotor, rightMotor);

  const makeWheel = () => {
    const wg = new THREE.Group();
    const tyre = new THREE.Mesh(new THREE.CylinderGeometry(0.035, 0.035, 0.024, 28), tyreRubber);
    tyre.rotation.x = Math.PI / 2;
    tyre.castShadow = true;
    wg.add(tyre);

    const hub = new THREE.Mesh(new THREE.CylinderGeometry(0.021, 0.021, 0.025, 20), silverMetal);
    hub.rotation.x = Math.PI / 2;
    wg.add(hub);

    // 3 cross spokes (= 6 spokes) so wheel rotation is clearly visible!
    for (let s = 0; s < 3; s++) {
      const spoke = new THREE.Mesh(new THREE.BoxGeometry(0.038, 0.005, 0.026), darkAlloy);
      spoke.rotation.z = (s * Math.PI) / 3;
      wg.add(spoke);
    }
    return wg;
  };

  const leftWheel = makeWheel();
  leftWheel.position.set(0, 0.035, -0.09);
  const rightWheel = makeWheel();
  rightWheel.position.set(0, 0.035, 0.09);
  root.add(leftWheel, rightWheel);

  // Front & rear caster ball transfers
  const casterGeo = new THREE.SphereGeometry(0.012, 14, 14);
  const frontCaster = new THREE.Mesh(casterGeo, silverMetal);
  frontCaster.position.set(0.078, 0.012, 0);
  const rearCaster = new THREE.Mesh(casterGeo, silverMetal);
  rearCaster.position.set(-0.078, 0.012, 0);
  root.add(frontCaster, rearCaster);

  // 3. Four Brass Standoffs + Battery Pack + Upper Avionics Deck
  const standoffGeo = new THREE.CylinderGeometry(0.004, 0.004, 0.044, 10);
  const standoffCoords: [number, number][] = [
    [0.058, 0.054],
    [0.058, -0.054],
    [-0.058, 0.054],
    [-0.058, -0.054],
  ];
  for (const [sx, sz] of standoffCoords) {
    const post = new THREE.Mesh(standoffGeo, brassMat);
    post.position.set(sx, 0.057, sz);
    root.add(post);
  }

  // Li-Po battery pack on lower deck
  const battery = new THREE.Mesh(
    new THREE.BoxGeometry(0.072, 0.022, 0.046),
    new THREE.MeshStandardMaterial({ color: 0x1e293b, roughness: 0.5, metalness: 0.2 })
  );
  battery.position.set(-0.015, 0.046, 0);
  root.add(battery);

  // Upper carbon-alloy plate
  const upperDeck = new THREE.Mesh(new THREE.CylinderGeometry(0.096, 0.096, 0.008, 36), darkAlloy);
  upperDeck.position.y = 0.082;
  upperDeck.castShadow = true;
  root.add(upperDeck);

  // STM32 Nucleo-F446RE PCB + MCU + Glowing OLED mini screen
  const nucleo = new THREE.Mesh(new THREE.BoxGeometry(0.082, 0.008, 0.068), pcbBlueMat);
  nucleo.position.set(0.012, 0.09, 0);
  root.add(nucleo);

  const mcuChip = new THREE.Mesh(
    new THREE.BoxGeometry(0.018, 0.004, 0.018),
    new THREE.MeshStandardMaterial({ color: 0x090d16, roughness: 0.3 })
  );
  mcuChip.position.set(0.018, 0.096, 0.006);
  root.add(mcuChip);

  const oledScreen = new THREE.Mesh(
    new THREE.BoxGeometry(0.024, 0.005, 0.032),
    new THREE.MeshStandardMaterial({
      color: 0x38bdf8,
      emissive: 0x22d3ee,
      emissiveIntensity: 0.9,
    })
  );
  oledScreen.position.set(0.042, 0.096, -0.012);
  root.add(oledScreen);

  // Forward laser alignment fin
  const noseArrow = new THREE.Mesh(
    new THREE.ConeGeometry(0.016, 0.042, 12),
    new THREE.MeshBasicMaterial({ color: 0xf0f9ff })
  );
  noseArrow.rotation.z = -Math.PI / 2;
  noseArrow.position.set(0.095, 0.088, 0);
  root.add(noseArrow);

  // 4. RPLIDAR Optical Scanner Assembly on Top Deck
  const lidarMount = new THREE.Mesh(new THREE.BoxGeometry(0.078, 0.024, 0.072), darkAlloy);
  lidarMount.position.set(-0.008, 0.11, 0);
  lidarMount.castShadow = true;
  root.add(lidarMount);

  // Side stepper-belt motor cylinder
  const beltMotor = new THREE.Mesh(new THREE.CylinderGeometry(0.014, 0.014, 0.026, 16), silverMetal);
  beltMotor.position.set(-0.036, 0.132, 0.02);
  root.add(beltMotor);

  const turretHead = new THREE.Group();
  turretHead.position.set(-0.004, LIDAR_HEIGHT - 0.012, 0);

  const puck = new THREE.Mesh(
    new THREE.CylinderGeometry(0.036, 0.038, 0.03, 32),
    new THREE.MeshStandardMaterial({
      color: 0x0f172a,
      metalness: 0.72,
      roughness: 0.22,
    })
  );
  puck.castShadow = true;

  const topCapRing = new THREE.Mesh(new THREE.TorusGeometry(0.034, 0.003, 10, 32), cyanGlowMat);
  topCapRing.rotation.x = Math.PI / 2;
  topCapRing.position.y = 0.015;

  // Dual optical emitter/receiver lenses
  const emitterLens = new THREE.Mesh(
    new THREE.CylinderGeometry(0.009, 0.009, 0.012, 16),
    new THREE.MeshStandardMaterial({
      color: 0xa5f3fc,
      emissive: 0x22d3ee,
      emissiveIntensity: 1.8,
    })
  );
  emitterLens.rotation.z = Math.PI / 2;
  emitterLens.position.set(0.033, 0.002, -0.009);

  const rxLens = emitterLens.clone();
  rxLens.position.set(0.033, 0.002, 0.009);

  turretHead.add(puck, topCapRing, emitterLens, rxLens);
  root.add(turretHead);

  return { root, leftWheel, rightWheel, turretHead, tailLedMat };
}

export const LidarArena3D: React.FC<{ compact?: boolean }> = ({ compact = false }) => {
  const mountRef = useRef<HTMLDivElement | null>(null);
  const ui = useRoverUi();
  const uiRef = useRef(ui);
  uiRef.current = ui;

  const [hoverCell, setHoverCell] = useState<[number, number] | null>(null);
  const resetOrbitRef = useRef<(() => void) | null>(null);

  useEffect(() => {
    const container = mountRef.current;
    if (!container) return;

    const renderer = new THREE.WebGLRenderer({
      antialias: true,
      preserveDrawingBuffer: true,
      powerPreference: 'high-performance',
    });
    renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    renderer.toneMapping = THREE.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.22;
    renderer.shadowMap.enabled = true;
    renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    container.appendChild(renderer.domElement);
    roverStore.canvas3d = renderer.domElement;

    const scene = new THREE.Scene();
    scene.background = new THREE.Color(0x050912);
    scene.fog = new THREE.FogExp2(0x050912, 0.062);

    // Industrial PBR metallic environment reflection (makes walls & chassis look crisp & 3D!)
    const pmrem = new THREE.PMREMGenerator(renderer);
    const envTex = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;
    scene.environment = envTex;
    scene.environmentIntensity = 0.75;

    const camera = new THREE.PerspectiveCamera(48, 1, 0.04, 32);
    camera.position.set(1.75, 3.45, 1.55);

    const controls = new OrbitControls(camera, renderer.domElement);
    controls.enableDamping = true;
    controls.dampingFactor = 0.07;
    controls.maxPolarAngle = Math.PI * 0.485;
    controls.minDistance = 0.42;
    controls.maxDistance = 9.5;
    controls.target.set(1.75, 0.08, -1.75);
    controls.update();

    resetOrbitRef.current = () => {
      roverStore.updateUi({ camera3dPreset: 'orbit' });
      camera.position.set(1.75, 3.45, 1.55);
      controls.target.set(1.75, 0.08, -1.75);
      controls.update();
    };

    // Multi-point architectural lighting with soft shadows
    scene.add(new THREE.HemisphereLight(0xbae6fd, 0x0f172a, 0.85));

    const keyLight = new THREE.DirectionalLight(0xf8fafc, 1.85);
    keyLight.position.set(4.6, 6.2, 2.8);
    keyLight.castShadow = true;
    keyLight.shadow.mapSize.set(1024, 1024);
    keyLight.shadow.camera.near = 0.5;
    keyLight.shadow.camera.far = 16;
    keyLight.shadow.camera.left = -3.4;
    keyLight.shadow.camera.right = 3.4;
    keyLight.shadow.camera.top = 3.4;
    keyLight.shadow.camera.bottom = -3.4;
    keyLight.shadow.bias = -0.0005;
    keyLight.target.position.set(1.75, 0, -1.75);
    scene.add(keyLight, keyLight.target);

    const rimLight = new THREE.DirectionalLight(0x38bdf8, 0.95);
    rimLight.position.set(-2.5, 3.8, -5.5);
    scene.add(rimLight);

    // Outer table plane & metallic arena bezel frame
    const outerMesh = new THREE.Mesh(
      new THREE.PlaneGeometry(9.0, 9.0).rotateX(-Math.PI / 2),
      new THREE.MeshStandardMaterial({ color: 0x04070e, roughness: 0.92, metalness: 0.1 })
    );
    outerMesh.position.set(1.75, -0.012, -1.75);
    outerMesh.receiveShadow = true;
    scene.add(outerMesh);

    // Metallic bevel platform frame surrounding the 3.50m x 3.50m arena
    const frameMat = new THREE.MeshStandardMaterial({
      color: 0x1e293b,
      metalness: 0.72,
      roughness: 0.32,
    });
    const borderThick = 0.08;
    const borderH = 0.036;
    const frameParts: [number, number, number, number, number][] = [
      [1.75, -borderThick * 0.5, ARENA_M + borderThick * 2, borderThick, borderH],
      [1.75, -(ARENA_M + borderThick * 0.5), ARENA_M + borderThick * 2, borderThick, borderH],
      [-borderThick * 0.5, -1.75, borderThick, ARENA_M, borderH],
      [ARENA_M + borderThick * 0.5, -1.75, borderThick, ARENA_M, borderH],
    ];
    for (const [fx, fz, fw, fd, fh] of frameParts) {
      const bm = new THREE.Mesh(new THREE.BoxGeometry(fw, fh, fd), frameMat);
      bm.position.set(fx, fh * 0.5 - 0.006, fz);
      bm.receiveShadow = true;
      bm.castShadow = true;
      scene.add(bm);
    }

    // 5x5 Arena Tactical Floor
    const floorTex = createArenaFloorTexture();
    const floorMesh = new THREE.Mesh(
      new THREE.PlaneGeometry(ARENA_M, ARENA_M).rotateX(-Math.PI / 2),
      new THREE.MeshStandardMaterial({
        map: floorTex,
        roughness: 0.68,
        metalness: 0.2,
      })
    );
    floorMesh.position.set(ARENA_M * 0.5, 0, -ARENA_M * 0.5);
    floorMesh.receiveShadow = true;
    scene.add(floorMesh);

    // Hover cell highlight tile
    const hoverMesh = new THREE.Mesh(
      new THREE.PlaneGeometry(CELL_M - 0.03, CELL_M - 0.03).rotateX(-Math.PI / 2),
      new THREE.MeshBasicMaterial({
        color: 0x22d3ee,
        transparent: true,
        opacity: 0.18,
        depthWrite: false,
      })
    );
    hoverMesh.visible = false;
    scene.add(hoverMesh);

    // =========================================================================
    // 1. High-Contrast SLAM Occupancy 3D Walls + Glowing Top Caps + Free Tiles
    // =========================================================================
    const totalCells = MAP_W * MAP_H;

    // 1a) Solid extruded SLAM wall blocks
    const wallVoxelGeo = new THREE.BoxGeometry(MAP_RES * 0.96, 1.0, MAP_RES * 0.96);
    const wallVoxelMat = new THREE.MeshStandardMaterial({
      color: 0xf43f5e,
      emissive: 0x9f1239,
      emissiveIntensity: 0.45,
      roughness: 0.25,
      metalness: 0.35,
    });
    const wallVoxelInst = new THREE.InstancedMesh(wallVoxelGeo, wallVoxelMat, totalCells);
    wallVoxelInst.count = 0;
    wallVoxelInst.castShadow = true;
    wallVoxelInst.receiveShadow = true;
    wallVoxelInst.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
    scene.add(wallVoxelInst);

    // 1b) Bright neon top caps on SLAM walls so top edges pop out sharply from every angle!
    const wallCapGeo = new THREE.BoxGeometry(MAP_RES * 0.98, 0.016, MAP_RES * 0.98);
    const wallCapMat = new THREE.MeshBasicMaterial({
      color: 0xfda4af,
    });
    const wallCapInst = new THREE.InstancedMesh(wallCapGeo, wallCapMat, totalCells);
    wallCapInst.count = 0;
    wallCapInst.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
    scene.add(wallCapInst);

    // 1c) Explored free-space floor tiles
    const freeTileGeo = new THREE.PlaneGeometry(MAP_RES * 0.96, MAP_RES * 0.96).rotateX(-Math.PI / 2);
    const freeTileMat = new THREE.MeshBasicMaterial({
      color: 0xffffff,
      transparent: true,
      opacity: 0.26,
      depthWrite: false,
    });
    const freeTileInst = new THREE.InstancedMesh(freeTileGeo, freeTileMat, totalCells);
    freeTileInst.count = 0;
    freeTileInst.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
    scene.add(freeTileInst);

    const cellHeights = new Float32Array(totalCells);
    let appliedMapVersion = -1;
    let animatingVoxels = false;
    const dummy = new THREE.Object3D();
    const colFreeDeep = new THREE.Color(0x0ea5e9);
    const colFreeSoft = new THREE.Color(0x0369a1);

    const syncVoxelMap = () => {
      const grid = roverStore.mapGrid;
      let wallIdx = 0;
      let freeIdx = 0;
      let stillGrowing = false;

      for (let gy = 0; gy < MAP_H; gy++) {
        const wz = -(MAP_OY + (gy + 0.5) * MAP_RES);
        for (let gx = 0; gx < MAP_W; gx++) {
          const cellIdx = gy * MAP_W + gx;
          const v = grid[cellIdx];
          if (v === 0) {
            cellHeights[cellIdx] = 0;
            continue;
          }
          const wx = MAP_OX + (gx + 0.5) * MAP_RES;
          if (v === 3) {
            const targetH = SLAM_WALL_HEIGHT;
            const curH = cellHeights[cellIdx] < 0.03 ? 0.05 : cellHeights[cellIdx];
            const nextH = curH + (targetH - curH) * 0.3;
            if (Math.abs(targetH - nextH) > 0.004) stillGrowing = true;
            cellHeights[cellIdx] = nextH;

            dummy.position.set(wx, nextH * 0.5, wz);
            dummy.scale.set(1, nextH, 1);
            dummy.updateMatrix();
            wallVoxelInst.setMatrixAt(wallIdx, dummy.matrix);

            dummy.position.set(wx, nextH + 0.009, wz);
            dummy.scale.set(1, 1, 1);
            dummy.updateMatrix();
            wallCapInst.setMatrixAt(wallIdx, dummy.matrix);
            wallIdx++;
          } else {
            dummy.position.set(wx, 0.0025, wz);
            dummy.scale.set(1, 1, 1);
            dummy.updateMatrix();
            freeTileInst.setMatrixAt(freeIdx, dummy.matrix);
            freeTileInst.setColorAt(freeIdx, v === 2 ? colFreeDeep : colFreeSoft);
            freeIdx++;
          }
        }
      }

      wallVoxelInst.count = wallIdx;
      wallVoxelInst.instanceMatrix.needsUpdate = true;
      wallCapInst.count = wallIdx;
      wallCapInst.instanceMatrix.needsUpdate = true;

      freeTileInst.count = freeIdx;
      freeTileInst.instanceMatrix.needsUpdate = true;
      if (freeTileInst.instanceColor) freeTileInst.instanceColor.needsUpdate = true;

      animatingVoxels = stillGrowing;
    };

    // =========================================================================
    // 2. Architectural 3-Tier Physical Maze Walls (Body + Corner Pillars + Neon Rails)
    // =========================================================================
    const truthGroup = new THREE.Group();
    scene.add(truthGroup);
    let appliedMazeVersion = -1;

    const rebuildTruthWalls = () => {
      while (truthGroup.children.length > 0) {
        const ch = truthGroup.children.pop()!;
        truthGroup.remove(ch);
      }
      const segs = roverStore.mazeSegments;
      if (segs.length === 0) return;

      // Frosted tactical slate-cyan armor wall body (opaque enough to read clearly, translucent enough not to hide rover!)
      const wallBodyMat = new THREE.MeshStandardMaterial({
        color: 0x1e3a5f,
        emissive: 0x0c4a6e,
        emissiveIntensity: 0.38,
        metalness: 0.35,
        roughness: 0.28,
        transparent: true,
        opacity: 0.72,
      });

      // Glowing top neon crest rail
      const topCrestMat = new THREE.MeshBasicMaterial({
        color: 0x38bdf8,
      });

      // Glowing floor contact trim rail
      const baseRailMat = new THREE.MeshBasicMaterial({
        color: 0x0284c7,
      });

      // Metallic corner pillars with glowing cap dots
      const pillarMat = new THREE.MeshStandardMaterial({
        color: 0x334155,
        metalness: 0.75,
        roughness: 0.25,
      });
      const pillarCapMat = new THREE.MeshBasicMaterial({ color: 0x7dd3fc });

      const seenPosts = new Set<string>();
      const addPillar = (wx: number, wy: number) => {
        const key = `${wx.toFixed(2)},${wy.toFixed(2)}`;
        if (seenPosts.has(key)) return;
        seenPosts.add(key);

        const postH = TRUTH_WALL_HEIGHT + 0.022;
        const post = new THREE.Mesh(
          new THREE.BoxGeometry(TRUTH_WALL_THICK * 1.28, postH, TRUTH_WALL_THICK * 1.28),
          pillarMat
        );
        post.position.set(wx, postH * 0.5, -wy);
        post.castShadow = true;
        post.receiveShadow = true;
        truthGroup.add(post);

        const cap = new THREE.Mesh(
          new THREE.BoxGeometry(TRUTH_WALL_THICK * 0.9, 0.012, TRUTH_WALL_THICK * 0.9),
          pillarCapMat
        );
        cap.position.set(wx, postH + 0.006, -wy);
        truthGroup.add(cap);
      };

      for (const [x1, y1, x2, y2] of segs) {
        const dx = x2 - x1;
        const dy = y2 - y1;
        const len = Math.hypot(dx, dy);
        if (len < 0.01) continue;
        const cx = (x1 + x2) * 0.5;
        const cz = -(y1 + y2) * 0.5;
        const ang = Math.atan2(dy, dx);

        // Main 4.6cm thick wall panel
        const panel = new THREE.Mesh(
          new THREE.BoxGeometry(len, TRUTH_WALL_HEIGHT, TRUTH_WALL_THICK),
          wallBodyMat
        );
        panel.position.set(cx, TRUTH_WALL_HEIGHT * 0.5, cz);
        panel.rotation.y = ang;
        panel.castShadow = true;
        panel.receiveShadow = true;
        truthGroup.add(panel);

        // Bright top neon spine
        const topRail = new THREE.Mesh(
          new THREE.BoxGeometry(len, 0.014, TRUTH_WALL_THICK * 0.55),
          topCrestMat
        );
        topRail.position.set(cx, TRUTH_WALL_HEIGHT + 0.007, cz);
        topRail.rotation.y = ang;
        truthGroup.add(topRail);

        // Floor contact skirting trim
        const baseRail = new THREE.Mesh(
          new THREE.BoxGeometry(len, 0.012, TRUTH_WALL_THICK * 1.18),
          baseRailMat
        );
        baseRail.position.set(cx, 0.006, cz);
        baseRail.rotation.y = ang;
        truthGroup.add(baseRail);

        addPillar(x1, y1);
        addPillar(x2, y2);
      }
    };

    // =========================================================================
    // 3. Detailed Multi-Part 3D Rover + Headlight + Safety Shield
    // =========================================================================
    const rover = buildDetailedRoverModel();
    scene.add(rover.root);

    const headLight = new THREE.SpotLight(0xe0f2fe, 2.2, 2.8, 0.62, 0.45, 1.1);
    headLight.position.set(0.095, 0.12, 0);
    const headTarget = new THREE.Object3D();
    headTarget.position.set(0.95, 0.02, 0);
    rover.root.add(headLight, headTarget);
    headLight.target = headTarget;

    const shieldPts: THREE.Vector3[] = [];
    for (let i = 0; i <= 24; i++) {
      const a = -0.42 + (i / 24) * 0.84;
      shieldPts.push(new THREE.Vector3(0.25 * Math.cos(a), 0.02, -0.25 * Math.sin(a)));
    }
    const shieldMat = new THREE.LineBasicMaterial({ color: 0x38bdf8, transparent: true, opacity: 0.78 });
    const shieldLine = new THREE.Line(new THREE.BufferGeometry().setFromPoints(shieldPts), shieldMat);
    rover.root.add(shieldLine);

    // Start (S) & Goal (E) 3D Beacons
    const startGroup = new THREE.Group();
    const startRing = new THREE.Mesh(
      new THREE.RingGeometry(0.085, 0.135, 32),
      new THREE.MeshBasicMaterial({ color: 0x10b981, side: THREE.DoubleSide })
    );
    startRing.rotation.x = -Math.PI / 2;
    startRing.position.y = 0.008;
    const startCore = new THREE.Mesh(
      new THREE.CylinderGeometry(0.04, 0.05, 0.018, 24),
      new THREE.MeshStandardMaterial({ color: 0x059669, emissive: 0x10b981, emissiveIntensity: 0.8 })
    );
    startCore.position.y = 0.01;
    startGroup.add(startRing, startCore);
    scene.add(startGroup);

    const goalGroup = new THREE.Group();
    const goalRing = new THREE.Mesh(
      new THREE.RingGeometry(0.095, 0.15, 36),
      new THREE.MeshBasicMaterial({ color: 0xf59e0b, side: THREE.DoubleSide, transparent: true, opacity: 0.9 })
    );
    goalRing.rotation.x = -Math.PI / 2;
    goalRing.position.y = 0.01;
    const goalCrystal = new THREE.Mesh(
      new THREE.OctahedronGeometry(0.072, 0),
      new THREE.MeshStandardMaterial({
        color: 0xfde68a,
        emissive: 0xf59e0b,
        emissiveIntensity: 1.1,
        metalness: 0.4,
        roughness: 0.15,
      })
    );
    goalCrystal.position.y = 0.2;
    const goalPillarBeam = new THREE.Mesh(
      new THREE.CylinderGeometry(0.025, 0.06, 0.36, 20, 1, true),
      new THREE.MeshBasicMaterial({
        color: 0xfbbf24,
        transparent: true,
        opacity: 0.15,
        side: THREE.DoubleSide,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
      })
    );
    goalPillarBeam.position.y = 0.18;
    goalGroup.add(goalRing, goalCrystal, goalPillarBeam);
    scene.add(goalGroup);

    // 3D Volumetric Laser Curtain + Beams + Afterglow Cloud
    const beamPos = new Float32Array(MAX_RAYS * 2 * 3);
    const beamGeo = new THREE.BufferGeometry();
    beamGeo.setAttribute('position', new THREE.BufferAttribute(beamPos, 3));
    beamGeo.setDrawRange(0, 0);
    const beamLines = new THREE.LineSegments(
      beamGeo,
      new THREE.LineBasicMaterial({
        color: 0x67e8f9,
        transparent: true,
        opacity: 0.52,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
      })
    );
    scene.add(beamLines);

    const fanPos = new Float32Array(MAX_RAYS * 3 * 3);
    const fanGeo = new THREE.BufferGeometry();
    fanGeo.setAttribute('position', new THREE.BufferAttribute(fanPos, 3));
    fanGeo.setDrawRange(0, 0);
    const fanMesh = new THREE.Mesh(
      fanGeo,
      new THREE.MeshBasicMaterial({
        color: 0x06b6d4,
        transparent: true,
        opacity: 0.15,
        side: THREE.DoubleSide,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
      })
    );
    scene.add(fanMesh);

    const hitPos = new Float32Array(MAX_HITS * 3);
    const hitCol = new Float32Array(MAX_HITS * 3);
    const hitGeo = new THREE.BufferGeometry();
    hitGeo.setAttribute('position', new THREE.BufferAttribute(hitPos, 3));
    hitGeo.setAttribute('color', new THREE.BufferAttribute(hitCol, 3));
    hitGeo.setDrawRange(0, 0);
    const hitPoints = new THREE.Points(
      hitGeo,
      new THREE.PointsMaterial({
        size: 0.068,
        map: createGlowSpriteTexture(),
        vertexColors: true,
        transparent: true,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
      })
    );
    scene.add(hitPoints);

    // Polylines (A* Path, Motion Trail, Reference Trajectory)
    const makePolyline = (maxPts: number, color: number, opacity = 0.95) => {
      const arr = new Float32Array(maxPts * 3);
      const geo = new THREE.BufferGeometry();
      geo.setAttribute('position', new THREE.BufferAttribute(arr, 3));
      geo.setDrawRange(0, 0);
      const mat = new THREE.LineBasicMaterial({ color, transparent: opacity < 1, opacity });
      const line = new THREE.Line(geo, mat);
      scene.add(line);
      return { line, geo, arr };
    };

    const astarLine = makePolyline(MAX_PATH_PTS, 0xfacc15, 0.98);
    const trailLine = makePolyline(MAX_TRAIL_PTS, 0x34d399, 0.92);
    const refLine = makePolyline(MAX_TRAIL_PTS, 0xc084fc, 0.6);

    // Pointer picking (<5px click vs OrbitControls drag)
    const raycaster = new THREE.Raycaster();
    const groundPlane = new THREE.Plane(new THREE.Vector3(0, 1, 0), 0);
    const hitVec = new THREE.Vector3();
    let downXY: [number, number] | null = null;

    const pickCell = (clientX: number, clientY: number): [number, number] | null => {
      const rect = renderer.domElement.getBoundingClientRect();
      const ndcX = ((clientX - rect.left) / rect.width) * 2 - 1;
      const ndcY = -((clientY - rect.top) / rect.height) * 2 + 1;
      raycaster.setFromCamera(new THREE.Vector2(ndcX, ndcY), camera);
      if (!raycaster.ray.intersectPlane(groundPlane, hitVec)) return null;
      const wx = hitVec.x;
      const wy = -hitVec.z;
      if (wx < 0 || wx > ARENA_M || wy < 0 || wy > ARENA_M) return null;
      const cx = Math.max(0, Math.min(4, Math.floor(wx / CELL_M)));
      const cy = Math.max(0, Math.min(4, Math.floor(wy / CELL_M)));
      return [cx, cy];
    };

    const onPointerDown = (e: PointerEvent) => {
      downXY = [e.clientX, e.clientY];
    };

    const onPointerMove = (e: PointerEvent) => {
      const cell = pickCell(e.clientX, e.clientY);
      setHoverCell(cell);
      if (cell) {
        const [wx, wy] = cellToWorld(cell[0], cell[1]);
        hoverMesh.position.set(wx, 0.004, -wy);
        hoverMesh.visible = true;
      } else {
        hoverMesh.visible = false;
      }
    };

    const onPointerUp = (e: PointerEvent) => {
      if (!downXY) return;
      const moved = Math.hypot(e.clientX - downXY[0], e.clientY - downXY[1]);
      downXY = null;
      if (moved > 5) return;
      const cell = pickCell(e.clientX, e.clientY);
      if (!cell) return;
      if (e.button === 0) {
        roverStore.updateUi({ startCell: cell });
      } else if (e.button === 2) {
        roverStore.updateUi({ goalCell: cell });
      }
    };

    const onContextMenu = (e: MouseEvent) => e.preventDefault();

    const dom = renderer.domElement;
    dom.addEventListener('pointerdown', onPointerDown);
    dom.addEventListener('pointermove', onPointerMove);
    dom.addEventListener('pointerup', onPointerUp);
    dom.addEventListener('contextmenu', onContextMenu);

    const resizeObserver = new ResizeObserver((entries) => {
      for (const entry of entries) {
        const { width, height } = entry.contentRect;
        if (width > 10 && height > 10) {
          camera.aspect = width / height;
          camera.updateProjectionMatrix();
          renderer.setSize(width, height);
        }
      }
    });
    resizeObserver.observe(container);

    const desiredCamPos = new THREE.Vector3();
    const desiredLookAt = new THREE.Vector3();
    const currentLookAt = new THREE.Vector3(1.75, 0.08, -1.75);

    let rafId = 0;
    const animate = (now: number) => {
      const state = uiRef.current;
      const frame = state.latestFrame;

      // 1. Update SLAM 3D Voxel Walls + Glowing Caps
      if (roverStore.mapVersion !== appliedMapVersion || animatingVoxels) {
        appliedMapVersion = roverStore.mapVersion;
        syncVoxelMap();
      }

      // 2. Update Architectural Physical Maze Walls
      truthGroup.visible = state.showTruthWalls && (state.mode === 'sim' || state.mode === 'replay');
      if (roverStore.mazeVersion !== appliedMazeVersion) {
        appliedMazeVersion = roverStore.mazeVersion;
        rebuildTruthWalls();
      }

      // 3. Update Multi-Part Rover Pose, Wheel Spokes & Turret Spin
      const activePose = roverStore.getDisplayPose(now);
      const [rx, ry, rth] = activePose;

      rover.root.position.set(rx, 0, -ry);
      rover.root.rotation.y = rth;
      rover.turretHead.rotation.y = (now * 0.014) % (Math.PI * 2);

      if (frame) {
        rover.leftWheel.rotation.z = -(frame.wd[0] / 0.035);
        rover.rightWheel.rotation.z = -(frame.wd[1] / 0.035);
        shieldMat.color.setHex(frame.front < 0.30 ? 0xf43f5e : 0x38bdf8);
        const tailHex = frame.fs !== 0 ? 0xf43f5e : frame.run === 1 ? 0x22d3ee : 0x10b981;
        rover.tailLedMat.color.setHex(tailHex);
        rover.tailLedMat.emissive.setHex(tailHex);
      }

      // 4. Start & Goal Beacons
      const [sx, sy] = cellToWorld(state.startCell[0], state.startCell[1]);
      const [gx, gy] = cellToWorld(state.goalCell[0], state.goalCell[1]);
      startGroup.position.set(sx, 0, -sy);
      goalGroup.position.set(gx, 0, -gy);
      goalCrystal.rotation.y = now * 0.0025;
      goalCrystal.position.y = 0.19 + Math.sin(now * 0.004) * 0.025;
      const pulseScale = 0.85 + ((now % 1400) / 1400) * 0.55;
      goalRing.scale.set(pulseScale, pulseScale, 1);

      // 5. 3D Laser Curtain & Spatial Beams (angled from turret height down/across onto walls!)
      const rays = roverStore.liveRays;
      const rMode = roverStore.liveRayMode;
      if (state.showLaserRays && (rMode === 'full72' || rMode === 'live36') && rays.length >= 12) {
        const n = Math.min(rays.length, MAX_RAYS);
        const originX = rx - 0.004 * Math.cos(rth);
        const originZ = -(ry - 0.004 * Math.sin(rth));

        for (let i = 0; i < n; i++) {
          const dist = Math.min(rays[i], 3.9);
          const ang = rth + (i * Math.PI * 2) / n;
          const hx = rx + dist * Math.cos(ang);
          const hz = -(ry + dist * Math.sin(ang));
          const hitY = dist < 3.82 ? LIDAR_HEIGHT : 0.03;

          const bOff = i * 6;
          beamPos[bOff] = originX;
          beamPos[bOff + 1] = LIDAR_HEIGHT;
          beamPos[bOff + 2] = originZ;
          beamPos[bOff + 3] = hx;
          beamPos[bOff + 4] = hitY;
          beamPos[bOff + 5] = hz;

          // Volumetric 3D laser cone connecting turret emitter directly to wall hit points!
          const nextIdx = (i + 1) % n;
          const nextDist = Math.min(rays[nextIdx], 3.9);
          const nextAng = rth + (nextIdx * Math.PI * 2) / n;
          const nextHitY = nextDist < 3.82 ? LIDAR_HEIGHT : 0.03;
          const fOff = i * 9;
          fanPos[fOff] = originX;
          fanPos[fOff + 1] = LIDAR_HEIGHT;
          fanPos[fOff + 2] = originZ;
          fanPos[fOff + 3] = hx;
          fanPos[fOff + 4] = hitY;
          fanPos[fOff + 5] = hz;
          fanPos[fOff + 6] = rx + nextDist * Math.cos(nextAng);
          fanPos[fOff + 7] = nextHitY;
          fanPos[fOff + 8] = -(ry + nextDist * Math.sin(nextAng));
        }
        beamGeo.attributes.position.needsUpdate = true;
        beamGeo.setDrawRange(0, n * 2);
        fanGeo.attributes.position.needsUpdate = true;
        fanGeo.setDrawRange(0, n * 3);
        beamLines.visible = true;
        fanMesh.visible = true;
      } else if (state.showLaserRays && frame) {
        const dirs = [
          { d: frame.front, a: 0 },
          { d: frame.left, a: Math.PI / 2 },
          { d: frame.right, a: -Math.PI / 2 },
        ];
        let vCount = 0;
        for (const item of dirs) {
          for (let s = -2; s <= 2; s++) {
            const ang = rth + item.a + s * 0.14;
            const dist = Math.min(item.d, 2.5);
            const off = vCount * 6;
            beamPos[off] = rx;
            beamPos[off + 1] = LIDAR_HEIGHT;
            beamPos[off + 2] = -ry;
            beamPos[off + 3] = rx + dist * Math.cos(ang);
            beamPos[off + 4] = LIDAR_HEIGHT;
            beamPos[off + 5] = -(ry + dist * Math.sin(ang));
            vCount++;
          }
        }
        beamGeo.attributes.position.needsUpdate = true;
        beamGeo.setDrawRange(0, vCount * 2);
        beamLines.visible = true;
        fanMesh.visible = false;
      } else {
        beamLines.visible = false;
        fanMesh.visible = false;
      }

      // 6. 3D Afterglow Point Cloud
      if (state.showLaserRays) {
        const hits = roverStore.laserHits;
        const lifeMs = 880;
        let outCount = 0;
        for (let i = hits.length - 1; i >= 0 && outCount < MAX_HITS; i--) {
          const age = now - hits[i].bornMs;
          if (age > lifeMs) continue;
          const intensity = Math.pow(1 - age / lifeMs, 1.45);
          const pOff = outCount * 3;
          hitPos[pOff] = hits[i].x;
          hitPos[pOff + 1] = LIDAR_HEIGHT + ((i % 7) - 3) * 0.015;
          hitPos[pOff + 2] = -hits[i].y;

          hitCol[pOff] = age < 100 ? 0.92 * intensity : 0.18 * intensity;
          hitCol[pOff + 1] = 0.94 * intensity;
          hitCol[pOff + 2] = 1.0 * intensity;
          outCount++;
        }
        hitGeo.attributes.position.needsUpdate = true;
        hitGeo.attributes.color.needsUpdate = true;
        hitGeo.setDrawRange(0, outCount);
        hitPoints.visible = true;
      } else {
        hitPoints.visible = false;
      }

      // 7. Polylines (A* Path, Motion Trail, Reference Trajectory)
      if (frame?.path && frame.path.length > 0) {
        const startIdx = Math.min(frame.path_idx ?? 0, frame.path.length - 1);
        astarLine.arr[0] = rx;
        astarLine.arr[1] = 0.032;
        astarLine.arr[2] = -ry;
        let k = 1;
        for (let i = startIdx; i < frame.path.length && k < MAX_PATH_PTS; i++) {
          astarLine.arr[k * 3] = frame.path[i][0];
          astarLine.arr[k * 3 + 1] = 0.032;
          astarLine.arr[k * 3 + 2] = -frame.path[i][1];
          k++;
        }
        astarLine.geo.attributes.position.needsUpdate = true;
        astarLine.geo.setDrawRange(0, k);
      } else {
        astarLine.geo.setDrawRange(0, 0);
      }

      const tr = roverStore.trail;
      const trLen = Math.min(tr.length, MAX_TRAIL_PTS - 1);
      for (let i = 0; i < trLen; i++) {
        trailLine.arr[i * 3] = tr[i][0];
        trailLine.arr[i * 3 + 1] = 0.02;
        trailLine.arr[i * 3 + 2] = -tr[i][1];
      }
      if (trLen >= 1) {
        trailLine.arr[trLen * 3] = rx;
        trailLine.arr[trLen * 3 + 1] = 0.02;
        trailLine.arr[trLen * 3 + 2] = -ry;
        trailLine.geo.attributes.position.needsUpdate = true;
        trailLine.geo.setDrawRange(0, trLen + 1);
      } else {
        trailLine.geo.setDrawRange(0, 0);
      }

      const rp = roverStore.referencePath;
      const rpLen = Math.min(rp.length, MAX_TRAIL_PTS);
      for (let i = 0; i < rpLen; i++) {
        refLine.arr[i * 3] = rp[i][0];
        refLine.arr[i * 3 + 1] = 0.015;
        refLine.arr[i * 3 + 2] = -rp[i][1];
      }
      refLine.geo.attributes.position.needsUpdate = true;
      refLine.geo.setDrawRange(0, rpLen);

      // 8. Multi-Rig Camera Director (Orbit / Chase / FPV)
      const preset = state.camera3dPreset;
      if (preset === 'orbit') {
        controls.enabled = true;
        controls.update();
      } else if (preset === 'chase') {
        controls.enabled = false;
        const backDist = 0.96;
        const camH = 0.78;
        desiredCamPos.set(rx - Math.cos(rth) * backDist, camH, -(ry - Math.sin(rth) * backDist));
        desiredLookAt.set(rx + Math.cos(rth) * 0.45, 0.09, -(ry + Math.sin(rth) * 0.45));
        camera.position.lerp(desiredCamPos, 0.09);
        currentLookAt.lerp(desiredLookAt, 0.14);
        camera.lookAt(currentLookAt);
      } else if (preset === 'fpv') {
        controls.enabled = false;
        desiredCamPos.set(rx - Math.cos(rth) * 0.04, 0.245, -(ry - Math.sin(rth) * 0.04));
        desiredLookAt.set(rx + Math.cos(rth) * 0.95, 0.13, -(ry + Math.sin(rth) * 0.95));
        camera.position.lerp(desiredCamPos, 0.28);
        currentLookAt.lerp(desiredLookAt, 0.28);
        camera.lookAt(currentLookAt);
      }

      renderer.render(scene, camera);
      rafId = requestAnimationFrame(animate);
    };

    rafId = requestAnimationFrame(animate);

    return () => {
      cancelAnimationFrame(rafId);
      resizeObserver.disconnect();
      dom.removeEventListener('pointerdown', onPointerDown);
      dom.removeEventListener('pointermove', onPointerMove);
      dom.removeEventListener('pointerup', onPointerUp);
      dom.removeEventListener('contextmenu', onContextMenu);
      controls.dispose();
      envTex.dispose();
      pmrem.dispose();
      renderer.dispose();
      if (roverStore.canvas3d === dom) roverStore.canvas3d = null;
      if (dom.parentNode === container) container.removeChild(dom);
    };
  }, []);

  const setCam = (p: Camera3DPreset) => roverStore.updateUi({ camera3dPreset: p });

  return (
    <div className="relative w-full h-full select-none overflow-hidden bg-[#050912]">
      <div ref={mountRef} className="w-full h-full" />

      {/* 3D Camera Director Pill */}
      <div className="absolute bottom-3 left-3 flex items-center gap-1 bg-slate-950/85 backdrop-blur-md border border-slate-800 rounded-xl p-1.5 text-xs shadow-xl">
        {(
          [
            ['orbit', '自由鸟瞰 Orbit'],
            ['chase', '追尾跟随 Chase'],
            ['fpv', '车载第一视角 FPV'],
          ] as const
        ).map(([key, label]) => (
          <button
            key={key}
            onClick={() => setCam(key)}
            className={`px-2.5 py-1 rounded-lg transition cursor-pointer ${
              ui.camera3dPreset === key
                ? 'bg-cyan-500/25 text-cyan-200 border border-cyan-400/40 font-semibold'
                : 'text-slate-400 hover:text-slate-200'
            }`}
          >
            {label}
          </button>
        ))}
        {ui.camera3dPreset === 'orbit' && (
          <button
            onClick={() => resetOrbitRef.current?.()}
            className="px-2 py-1 rounded-lg text-slate-400 hover:text-cyan-300 cursor-pointer"
            title="重置鸟瞰相机位置"
          >
            归位
          </button>
        )}
      </div>

      {/* Hover cell coordinate badge in 3D */}
      {hoverCell && !compact && (
        <div className="absolute top-14 left-3 bg-slate-900/85 backdrop-blur border border-cyan-500/30 rounded-lg px-2.5 py-1 text-[11px] font-mono text-cyan-200 pointer-events-none">
          3D 拾取格 ({hoverCell[0]},{hoverCell[1]}) · ({cellToWorld(hoverCell[0], hoverCell[1]).join(', ')})m · 短点左键S / 右键E
        </div>
      )}

      {/* Layer toggles when in standalone 3D view */}
      {!compact && (
        <div className="absolute bottom-3 right-3 flex items-center gap-1.5 bg-slate-950/85 backdrop-blur-md border border-slate-800 rounded-xl p-1.5 text-xs shadow-xl">
          <button
            onClick={() => roverStore.updateUi({ showLaserRays: !ui.showLaserRays })}
            className={`px-2.5 py-1 rounded-lg transition cursor-pointer ${
              ui.showLaserRays ? 'bg-cyan-500/20 text-cyan-300 border border-cyan-500/40' : 'text-slate-400 hover:text-slate-200'
            }`}
          >
            激光与余辉
          </button>
          {(ui.mode === 'sim' || ui.mode === 'replay') && (
            <button
              onClick={() => roverStore.updateUi({ showTruthWalls: !ui.showTruthWalls })}
              className={`px-2.5 py-1 rounded-lg transition cursor-pointer ${
                ui.showTruthWalls ? 'bg-slate-700/70 text-slate-200 border border-slate-600' : 'text-slate-400 hover:text-slate-200'
              }`}
            >
              立体迷宫墙
            </button>
          )}
          <button
            onClick={() => roverStore.updateUi({ showPpiScope: !ui.showPpiScope })}
            className={`px-2.5 py-1 rounded-lg transition cursor-pointer ${
              ui.showPpiScope ? 'bg-indigo-500/20 text-indigo-300 border border-indigo-500/40' : 'text-slate-400 hover:text-slate-200'
            }`}
          >
            雷达盘
          </button>
        </div>
      )}
    </div>
  );
};
