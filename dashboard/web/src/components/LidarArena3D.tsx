import React, { useEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';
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
const WALL_HEIGHT = 0.28;
const LIDAR_HEIGHT = 0.145;

function createArenaFloorTexture(): THREE.CanvasTexture {
  const size = 1024;
  const canvas = document.createElement('canvas');
  canvas.width = size;
  canvas.height = size;
  const ctx = canvas.getContext('2d')!;

  ctx.fillStyle = '#070d19';
  ctx.fillRect(0, 0, size, size);

  const cellPx = size / 5;

  // Subtle sub-grid (14 cm nav grid feel)
  ctx.strokeStyle = 'rgba(30, 58, 95, 0.26)';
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

  // Main 5x5 cell borders (0.70 m each)
  ctx.strokeStyle = 'rgba(56, 189, 248, 0.42)';
  ctx.lineWidth = 3;
  for (let i = 0; i <= 5; i++) {
    const p = i * cellPx;
    ctx.beginPath();
    ctx.moveTo(p, 0);
    ctx.lineTo(p, size);
    ctx.moveTo(0, p);
    ctx.lineTo(size, p);
    ctx.stroke();
  }

  // Cell labels (row, col) and centre crosshairs
  for (let r = 0; r < 5; r++) {
    for (let c = 0; c < 5; c++) {
      const x0 = c * cellPx;
      const y0 = r * cellPx;
      const cx = x0 + cellPx * 0.5;
      const cy = y0 + cellPx * 0.5;

      ctx.strokeStyle = 'rgba(56, 189, 248, 0.22)';
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.moveTo(cx - 10, cy);
      ctx.lineTo(cx + 10, cy);
      ctx.moveTo(cx, cy - 10);
      ctx.lineTo(cx, cy + 10);
      ctx.stroke();

      ctx.fillStyle = 'rgba(148, 163, 184, 0.58)';
      ctx.font = 'bold 24px ui-monospace, Consolas, monospace';
      ctx.fillText(`(${r},${c})`, x0 + 16, y0 + 34);

      const [wx, wy] = cellToWorld(r, c);
      ctx.fillStyle = 'rgba(100, 116, 139, 0.45)';
      ctx.font = '17px ui-monospace, Consolas, monospace';
      ctx.fillText(`${wx.toFixed(2)},${wy.toFixed(2)}m`, x0 + 16, y0 + cellPx - 16);
    }
  }

  const tex = new THREE.CanvasTexture(canvas);
  tex.anisotropy = 4;
  tex.needsUpdate = true;
  return tex;
}

function createGlowSpriteTexture(): THREE.CanvasTexture {
  const size = 64;
  const c = document.createElement('canvas');
  c.width = size;
  c.height = size;
  const ctx = c.getContext('2d')!;
  const g = ctx.createRadialGradient(size / 2, size / 2, 2, size / 2, size / 2, size / 2);
  g.addColorStop(0, 'rgba(255, 255, 255, 1)');
  g.addColorStop(0.35, 'rgba(103, 232, 249, 0.85)');
  g.addColorStop(1, 'rgba(34, 211, 238, 0)');
  ctx.fillStyle = g;
  ctx.fillRect(0, 0, size, size);
  const tex = new THREE.CanvasTexture(c);
  tex.needsUpdate = true;
  return tex;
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

    const scene = new THREE.Scene();
    scene.background = new THREE.Color(0x060a12);
    scene.fog = new THREE.FogExp2(0x060a12, 0.075);

    const camera = new THREE.PerspectiveCamera(50, 1, 0.04, 30);
    camera.position.set(1.75, 3.6, 1.45);

    const renderer = new THREE.WebGLRenderer({
      antialias: true,
      preserveDrawingBuffer: true, // Enables crisp 1-click PNG report screenshots
      powerPreference: 'high-performance',
    });
    renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    renderer.toneMapping = THREE.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.15;
    container.appendChild(renderer.domElement);
    roverStore.canvas3d = renderer.domElement;

    const controls = new OrbitControls(camera, renderer.domElement);
    controls.enableDamping = true;
    controls.dampingFactor = 0.07;
    controls.maxPolarAngle = Math.PI * 0.485;
    controls.minDistance = 0.45;
    controls.maxDistance = 9.5;
    controls.target.set(1.75, 0.05, -1.75);
    controls.update();

    resetOrbitRef.current = () => {
      roverStore.updateUi({ camera3dPreset: 'orbit' });
      camera.position.set(1.75, 3.65, 1.45);
      controls.target.set(1.75, 0.05, -1.75);
      controls.update();
    };

    // Lighting
    scene.add(new THREE.AmbientLight(0x8bb8e8, 0.85));
    const dirLight = new THREE.DirectionalLight(0xe0f2fe, 1.25);
    dirLight.position.set(3.5, 6.0, 2.0);
    scene.add(dirLight);
    const rimLight = new THREE.DirectionalLight(0x38bdf8, 0.55);
    rimLight.position.set(-2.0, 3.0, -5.0);
    scene.add(rimLight);

    // Outer dark base platform [-0.65..4.15]
    const outerGeo = new THREE.PlaneGeometry(4.8, 4.8);
    outerGeo.rotateX(-Math.PI / 2);
    const outerMat = new THREE.MeshStandardMaterial({
      color: 0x050911,
      roughness: 0.9,
      metalness: 0.1,
    });
    const outerMesh = new THREE.Mesh(outerGeo, outerMat);
    outerMesh.position.set(1.75, -0.004, -1.75);
    scene.add(outerMesh);

    // 5x5 Arena Tactical Floor [0..3.50] x [0..3.50]
    const floorTex = createArenaFloorTexture();
    const floorGeo = new THREE.PlaneGeometry(ARENA_M, ARENA_M);
    floorGeo.rotateX(-Math.PI / 2);
    const floorMat = new THREE.MeshStandardMaterial({
      map: floorTex,
      roughness: 0.72,
      metalness: 0.18,
    });
    const floorMesh = new THREE.Mesh(floorGeo, floorMat);
    floorMesh.position.set(ARENA_M * 0.5, 0, -ARENA_M * 0.5);
    scene.add(floorMesh);

    // Hover cell highlight tile
    const hoverGeo = new THREE.PlaneGeometry(CELL_M - 0.03, CELL_M - 0.03);
    hoverGeo.rotateX(-Math.PI / 2);
    const hoverMat = new THREE.MeshBasicMaterial({
      color: 0x22d3ee,
      transparent: true,
      opacity: 0.16,
      depthWrite: false,
    });
    const hoverMesh = new THREE.Mesh(hoverGeo, hoverMat);
    hoverMesh.visible = false;
    scene.add(hoverMesh);

    // Dynamic Occupancy Grid 3D Voxels (InstancedMesh: up to 9216 cells in 1 draw call)
    const totalCells = MAP_W * MAP_H;
    const voxelGeo = new THREE.BoxGeometry(MAP_RES * 0.9, 1.0, MAP_RES * 0.9);
    const voxelMat = new THREE.MeshStandardMaterial({
      color: 0xffffff,
      roughness: 0.32,
      metalness: 0.25,
    });
    const voxelInst = new THREE.InstancedMesh(voxelGeo, voxelMat, totalCells);
    voxelInst.count = 0;
    voxelInst.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
    scene.add(voxelInst);

    const cellHeights = new Float32Array(totalCells);
    let appliedMapVersion = -1;
    let animatingVoxels = false;
    const dummy = new THREE.Object3D();
    const colWallTop = new THREE.Color(0xfb7185);
    const colFree = new THREE.Color(0x0c4a6e);
    const colLightFree = new THREE.Color(0x082f49);

    const syncVoxelMap = () => {
      const grid = roverStore.mapGrid;
      let idx = 0;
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
            const targetH = WALL_HEIGHT;
            const curH = cellHeights[cellIdx] < 0.03 ? 0.04 : cellHeights[cellIdx];
            const nextH = curH + (targetH - curH) * 0.28;
            if (Math.abs(targetH - nextH) > 0.004) stillGrowing = true;
            cellHeights[cellIdx] = nextH;

            dummy.position.set(wx, nextH * 0.5, wz);
            dummy.scale.set(1, nextH, 1);
            dummy.updateMatrix();
            voxelInst.setMatrixAt(idx, dummy.matrix);
            voxelInst.setColorAt(idx, colWallTop);
            idx++;
          } else {
            const h = 0.005;
            dummy.position.set(wx, h * 0.5, wz);
            dummy.scale.set(1.04, h, 1.04);
            dummy.updateMatrix();
            voxelInst.setMatrixAt(idx, dummy.matrix);
            voxelInst.setColorAt(idx, v === 2 ? colFree : colLightFree);
            idx++;
          }
        }
      }
      voxelInst.count = idx;
      voxelInst.instanceMatrix.needsUpdate = true;
      if (voxelInst.instanceColor) voxelInst.instanceColor.needsUpdate = true;
      animatingVoxels = stillGrowing;
    };

    // Holographic Ground-Truth Maze Walls Group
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

      const glassMat = new THREE.MeshStandardMaterial({
        color: 0x38bdf8,
        transparent: true,
        opacity: 0.14,
        roughness: 0.2,
        depthWrite: false,
      });
      const edgePts: number[] = [];
      const h = 0.31;

      for (const [x1, y1, x2, y2] of segs) {
        const dx = x2 - x1;
        const dy = y2 - y1;
        const len = Math.hypot(dx, dy);
        if (len < 0.01) continue;
        const cx = (x1 + x2) * 0.5;
        const cz = -(y1 + y2) * 0.5;
        const ang = Math.atan2(dy, dx);

        const g = new THREE.BoxGeometry(len, h, 0.018);
        const m = new THREE.Mesh(g, glassMat);
        m.position.set(cx, h * 0.5, cz);
        m.rotation.y = ang;
        truthGroup.add(m);

        edgePts.push(x1, h, -y1, x2, h, -y2);
      }

      const lineGeo = new THREE.BufferGeometry();
      lineGeo.setAttribute('position', new THREE.Float32BufferAttribute(edgePts, 3));
      const lineMat = new THREE.LineBasicMaterial({
        color: 0x7dd3fc,
        transparent: true,
        opacity: 0.42,
      });
      truthGroup.add(new THREE.LineSegments(lineGeo, lineMat));
    };

    // 3D Rover Assembly
    const roverGroup = new THREE.Group();
    scene.add(roverGroup);

    const chassisMat = new THREE.MeshStandardMaterial({ color: 0x0f172a, metalness: 0.55, roughness: 0.35 });
    const rimMat = new THREE.MeshStandardMaterial({ color: 0x38bdf8, emissive: 0x0ea5e9, emissiveIntensity: 0.45 });
    const boardMat = new THREE.MeshStandardMaterial({ color: 0x1e3a8a, roughness: 0.4 });
    const tyreMat = new THREE.MeshStandardMaterial({ color: 0x1e293b, roughness: 0.85 });

    const basePlate = new THREE.Mesh(new THREE.CylinderGeometry(0.11, 0.11, 0.032, 32), chassisMat);
    basePlate.position.y = 0.038;
    roverGroup.add(basePlate);

    const bumperRing = new THREE.Mesh(new THREE.TorusGeometry(0.112, 0.005, 12, 36), rimMat);
    bumperRing.rotation.x = Math.PI / 2;
    bumperRing.position.y = 0.04;
    roverGroup.add(bumperRing);

    const nucleoBoard = new THREE.Mesh(new THREE.BoxGeometry(0.085, 0.018, 0.07), boardMat);
    nucleoBoard.position.set(0.01, 0.064, 0);
    roverGroup.add(nucleoBoard);

    // Nose direction fin
    const noseCone = new THREE.Mesh(
      new THREE.ConeGeometry(0.022, 0.055, 12),
      new THREE.MeshBasicMaterial({ color: 0xe0f2fe })
    );
    noseCone.rotation.z = -Math.PI / 2;
    noseCone.position.set(0.095, 0.06, 0);
    roverGroup.add(noseCone);

    // Left & Right Wheels
    const wheelGeo = new THREE.CylinderGeometry(0.034, 0.034, 0.022, 20);
    wheelGeo.rotateX(Math.PI / 2);
    const leftWheel = new THREE.Mesh(wheelGeo, tyreMat);
    leftWheel.position.set(0, 0.034, -0.086);
    const rightWheel = new THREE.Mesh(wheelGeo, tyreMat);
    rightWheel.position.set(0, 0.034, 0.086);
    roverGroup.add(leftWheel, rightWheel);

    // Spinning LiDAR Turret
    const turretBase = new THREE.Mesh(
      new THREE.CylinderGeometry(0.036, 0.04, 0.042, 24),
      new THREE.MeshStandardMaterial({ color: 0x1e293b, metalness: 0.6, roughness: 0.3 })
    );
    turretBase.position.set(-0.01, 0.095, 0);
    roverGroup.add(turretBase);

    const turretHead = new THREE.Group();
    turretHead.position.set(-0.01, LIDAR_HEIGHT, 0);
    const dome = new THREE.Mesh(
      new THREE.CylinderGeometry(0.034, 0.034, 0.026, 24),
      new THREE.MeshStandardMaterial({
        color: 0x0891b2,
        emissive: 0x22d3ee,
        emissiveIntensity: 0.65,
        metalness: 0.4,
        roughness: 0.2,
      })
    );
    const lens = new THREE.Mesh(
      new THREE.BoxGeometry(0.038, 0.012, 0.016),
      new THREE.MeshBasicMaterial({ color: 0xa5f3fc })
    );
    lens.position.x = 0.018;
    turretHead.add(dome, lens);
    roverGroup.add(turretHead);

    // Headlight spotlight for immersive corridor lighting in FPV / Chase modes
    const headLight = new THREE.SpotLight(0xbae6fd, 1.4, 2.6, 0.58, 0.5, 1.2);
    headLight.position.set(0.09, 0.11, 0);
    const headTarget = new THREE.Object3D();
    headTarget.position.set(0.9, 0.02, 0);
    roverGroup.add(headLight, headTarget);
    headLight.target = headTarget;

    // 0.25m Front Braking Shield Arc
    const shieldPts: THREE.Vector3[] = [];
    for (let i = 0; i <= 20; i++) {
      const a = -0.42 + (i / 20) * 0.84;
      shieldPts.push(new THREE.Vector3(0.25 * Math.cos(a), 0.018, -0.25 * Math.sin(a)));
    }
    const shieldGeo = new THREE.BufferGeometry().setFromPoints(shieldPts);
    const shieldMat = new THREE.LineBasicMaterial({ color: 0x38bdf8, transparent: true, opacity: 0.65 });
    const shieldLine = new THREE.Line(shieldGeo, shieldMat);
    roverGroup.add(shieldLine);

    // Start (S) & Goal (E) 3D Beacons
    const startBeacon = new THREE.Mesh(
      new THREE.RingGeometry(0.08, 0.125, 28),
      new THREE.MeshBasicMaterial({ color: 0x10b981, side: THREE.DoubleSide })
    );
    startBeacon.rotation.x = -Math.PI / 2;
    startBeacon.position.y = 0.008;
    scene.add(startBeacon);

    const goalGroup = new THREE.Group();
    const goalRing = new THREE.Mesh(
      new THREE.RingGeometry(0.09, 0.14, 32),
      new THREE.MeshBasicMaterial({ color: 0xf59e0b, side: THREE.DoubleSide, transparent: true, opacity: 0.85 })
    );
    goalRing.rotation.x = -Math.PI / 2;
    goalRing.position.y = 0.01;
    const goalCrystal = new THREE.Mesh(
      new THREE.OctahedronGeometry(0.065, 0),
      new THREE.MeshStandardMaterial({
        color: 0xfbbf24,
        emissive: 0xf59e0b,
        emissiveIntensity: 0.75,
        metalness: 0.3,
        roughness: 0.2,
      })
    );
    goalCrystal.position.y = 0.18;
    goalGroup.add(goalRing, goalCrystal);
    scene.add(goalGroup);

    // Pre-allocated 3D Laser Beams (LineSegments) & Visibility Fan Mesh
    const beamPos = new Float32Array(MAX_RAYS * 2 * 3);
    const beamGeo = new THREE.BufferGeometry();
    beamGeo.setAttribute('position', new THREE.BufferAttribute(beamPos, 3));
    beamGeo.setDrawRange(0, 0);
    const beamMat = new THREE.LineBasicMaterial({
      color: 0x22d3ee,
      transparent: true,
      opacity: 0.42,
      blending: THREE.AdditiveBlending,
      depthWrite: false,
    });
    const beamLines = new THREE.LineSegments(beamGeo, beamMat);
    scene.add(beamLines);

    const fanPos = new Float32Array(MAX_RAYS * 3 * 3);
    const fanGeo = new THREE.BufferGeometry();
    fanGeo.setAttribute('position', new THREE.BufferAttribute(fanPos, 3));
    fanGeo.setDrawRange(0, 0);
    const fanMat = new THREE.MeshBasicMaterial({
      color: 0x06b6d4,
      transparent: true,
      opacity: 0.11,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      depthWrite: false,
    });
    const fanMesh = new THREE.Mesh(fanGeo, fanMat);
    scene.add(fanMesh);

    // 3D Laser Afterglow Point Cloud
    const hitPos = new Float32Array(MAX_HITS * 3);
    const hitCol = new Float32Array(MAX_HITS * 3);
    const hitGeo = new THREE.BufferGeometry();
    hitGeo.setAttribute('position', new THREE.BufferAttribute(hitPos, 3));
    hitGeo.setAttribute('color', new THREE.BufferAttribute(hitCol, 3));
    hitGeo.setDrawRange(0, 0);
    const hitMat = new THREE.PointsMaterial({
      size: 0.055,
      map: createGlowSpriteTexture(),
      vertexColors: true,
      transparent: true,
      blending: THREE.AdditiveBlending,
      depthWrite: false,
    });
    const hitPoints = new THREE.Points(hitGeo, hitMat);
    scene.add(hitPoints);

    // Dynamic Path, Trail & Reference Polylines
    const makePolyline = (maxPts: number, color: number, opacity = 0.9) => {
      const arr = new Float32Array(maxPts * 3);
      const geo = new THREE.BufferGeometry();
      geo.setAttribute('position', new THREE.BufferAttribute(arr, 3));
      geo.setDrawRange(0, 0);
      const mat = new THREE.LineBasicMaterial({ color, transparent: opacity < 1, opacity });
      const line = new THREE.Line(geo, mat);
      scene.add(line);
      return { line, geo, arr };
    };

    const astarLine = makePolyline(MAX_PATH_PTS, 0xfacc15, 0.95);
    const trailLine = makePolyline(MAX_TRAIL_PTS, 0x10b981, 0.88);
    const refLine = makePolyline(MAX_TRAIL_PTS, 0xc084fc, 0.55);

    // Pointer picking (distinguish <5px click from OrbitControls drag!)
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
      const col = Math.max(0, Math.min(4, Math.floor(wx / CELL_M)));
      const cy = Math.max(0, Math.min(4, Math.floor(wy / CELL_M)));
      return [4 - cy, col];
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
      if (moved > 5) return; // Was an orbit/pan drag, do not alter start/goal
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

    // Smooth camera chase vectors
    const desiredCamPos = new THREE.Vector3();
    const desiredLookAt = new THREE.Vector3();
    const currentLookAt = new THREE.Vector3(1.75, 0.08, -1.75);

    let rafId = 0;
    const animate = (now: number) => {
      const state = uiRef.current;
      const frame = state.latestFrame;

      // 1. Update 3D Voxels on map version change or active growth animation
      if (roverStore.mapVersion !== appliedMapVersion || animatingVoxels) {
        appliedMapVersion = roverStore.mapVersion;
        syncVoxelMap();
      }

      // 2. Update Holographic Truth Walls
      truthGroup.visible = state.showTruthWalls && (state.mode === 'sim' || state.mode === 'replay');
      if (roverStore.mazeVersion !== appliedMazeVersion) {
        appliedMazeVersion = roverStore.mazeVersion;
        rebuildTruthWalls();
      }

      // 3. Update Rover Pose & Wheel/Turret Spin
      const defaultStart = cellToWorld(state.startCell[0], state.startCell[1]);
      const activePose: [number, number, number] = frame
        ? frame.true_pose || frame.pose
        : [defaultStart[0], defaultStart[1], 0];
      const [rx, ry, rth] = activePose;

      roverGroup.position.set(rx, 0, -ry);
      roverGroup.rotation.y = rth;
      turretHead.rotation.y = (now * 0.012) % (Math.PI * 2);

      if (frame) {
        leftWheel.rotation.z = -(frame.wd[0] / 0.034);
        rightWheel.rotation.z = -(frame.wd[1] / 0.034);
        shieldMat.color.setHex(frame.front < 0.30 ? 0xf43f5e : 0x38bdf8);
      }

      // 4. Start & Goal Beacons
      const [sx, sy] = cellToWorld(state.startCell[0], state.startCell[1]);
      const [gx, gy] = cellToWorld(state.goalCell[0], state.goalCell[1]);
      startBeacon.position.set(sx, 0.008, -sy);
      goalGroup.position.set(gx, 0, -gy);
      goalCrystal.rotation.y = now * 0.0025;
      goalCrystal.position.y = 0.17 + Math.sin(now * 0.004) * 0.025;
      const pulseScale = 0.85 + ((now % 1400) / 1400) * 0.55;
      goalRing.scale.set(pulseScale, pulseScale, 1);

      // 5. 3D Laser Rays & Visibility Cone
      const rays = roverStore.liveRays;
      const rMode = roverStore.liveRayMode;
      if (state.showLaserRays && (rMode === 'full72' || rMode === 'live36') && rays.length >= 12) {
        const n = Math.min(rays.length, MAX_RAYS);
        const originX = rx - 0.01 * Math.cos(rth);
        const originZ = -(ry - 0.01 * Math.sin(rth));

        for (let i = 0; i < n; i++) {
          const dist = Math.min(rays[i], 3.9);
          const ang = rth + (i * Math.PI * 2) / n;
          const hx = rx + dist * Math.cos(ang);
          const hz = -(ry + dist * Math.sin(ang));
          const hitY = dist < 3.82 ? LIDAR_HEIGHT : 0.04;

          const bOff = i * 6;
          beamPos[bOff] = originX;
          beamPos[bOff + 1] = LIDAR_HEIGHT;
          beamPos[bOff + 2] = originZ;
          beamPos[bOff + 3] = hx;
          beamPos[bOff + 4] = hitY;
          beamPos[bOff + 5] = hz;

          const nextIdx = (i + 1) % n;
          const nextDist = Math.min(rays[nextIdx], 3.9);
          const nextAng = rth + (nextIdx * Math.PI * 2) / n;
          const fOff = i * 9;
          fanPos[fOff] = originX;
          fanPos[fOff + 1] = 0.02;
          fanPos[fOff + 2] = originZ;
          fanPos[fOff + 3] = hx;
          fanPos[fOff + 4] = 0.02;
          fanPos[fOff + 5] = hz;
          fanPos[fOff + 6] = rx + nextDist * Math.cos(nextAng);
          fanPos[fOff + 7] = 0.02;
          fanPos[fOff + 8] = -(ry + nextDist * Math.sin(nextAng));
        }
        beamGeo.attributes.position.needsUpdate = true;
        beamGeo.setDrawRange(0, n * 2);
        fanGeo.attributes.position.needsUpdate = true;
        fanGeo.setDrawRange(0, n * 3);
        beamLines.visible = true;
        fanMesh.visible = true;
      } else if (state.showLaserRays && frame) {
        // Fallback 3-beam spatial fan for unmodified live firmware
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
          const intensity = Math.pow(1 - age / lifeMs, 1.5);
          const pOff = outCount * 3;
          hitPos[pOff] = hits[i].x;
          hitPos[pOff + 1] = LIDAR_HEIGHT + ((i % 5) - 2) * 0.018;
          hitPos[pOff + 2] = -hits[i].y;

          hitCol[pOff] = age < 90 ? 0.85 * intensity : 0.13 * intensity;
          hitCol[pOff + 1] = 0.88 * intensity;
          hitCol[pOff + 2] = 0.98 * intensity;
          outCount++;
        }
        hitGeo.attributes.position.needsUpdate = true;
        hitGeo.attributes.color.needsUpdate = true;
        hitGeo.setDrawRange(0, outCount);
        hitPoints.visible = true;
      } else {
        hitPoints.visible = false;
      }

      // 7. Update Polylines (A* Path, Motion Trail, Reference Trajectory)
      if (frame?.path && frame.path.length > 0) {
        const startIdx = Math.min(frame.path_idx ?? 0, frame.path.length - 1);
        let k = 0;
        astarLine.arr[0] = rx;
        astarLine.arr[1] = 0.028;
        astarLine.arr[2] = -ry;
        k = 1;
        for (let i = startIdx; i < frame.path.length && k < MAX_PATH_PTS; i++) {
          astarLine.arr[k * 3] = frame.path[i][0];
          astarLine.arr[k * 3 + 1] = 0.028;
          astarLine.arr[k * 3 + 2] = -frame.path[i][1];
          k++;
        }
        astarLine.geo.attributes.position.needsUpdate = true;
        astarLine.geo.setDrawRange(0, k);
      } else {
        astarLine.geo.setDrawRange(0, 0);
      }

      const tr = roverStore.trail;
      const trLen = Math.min(tr.length, MAX_TRAIL_PTS);
      for (let i = 0; i < trLen; i++) {
        trailLine.arr[i * 3] = tr[i][0];
        trailLine.arr[i * 3 + 1] = 0.018;
        trailLine.arr[i * 3 + 2] = -tr[i][1];
      }
      trailLine.geo.attributes.position.needsUpdate = true;
      trailLine.geo.setDrawRange(0, trLen);

      const rp = roverStore.referencePath;
      const rpLen = Math.min(rp.length, MAX_TRAIL_PTS);
      for (let i = 0; i < rpLen; i++) {
        refLine.arr[i * 3] = rp[i][0];
        refLine.arr[i * 3 + 1] = 0.014;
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
        const backDist = 0.92;
        const camH = 0.72;
        desiredCamPos.set(rx - Math.cos(rth) * backDist, camH, -(ry - Math.sin(rth) * backDist));
        desiredLookAt.set(rx + Math.cos(rth) * 0.45, 0.08, -(ry + Math.sin(rth) * 0.45));
        camera.position.lerp(desiredCamPos, 0.09);
        currentLookAt.lerp(desiredLookAt, 0.14);
        camera.lookAt(currentLookAt);
      } else if (preset === 'fpv') {
        controls.enabled = false;
        desiredCamPos.set(rx - Math.cos(rth) * 0.04, 0.225, -(ry - Math.sin(rth) * 0.04));
        desiredLookAt.set(rx + Math.cos(rth) * 0.95, 0.12, -(ry + Math.sin(rth) * 0.95));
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
      renderer.dispose();
      if (roverStore.canvas3d === dom) roverStore.canvas3d = null;
      if (dom.parentNode === container) container.removeChild(dom);
    };
  }, []);

  const setCam = (p: Camera3DPreset) => roverStore.updateUi({ camera3dPreset: p });

  return (
    <div className="relative w-full h-full select-none overflow-hidden bg-[#060a12]">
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
    </div>
  );
};
