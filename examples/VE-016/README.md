# Vertical Showcase

Open [VerticalShowcase.velevel](VerticalShowcase.velevel) with **File → Open**. Keep the adjacent textures directory. For the entry view, choose **Camera** in 2D, start at approximately (−222, 0), drag toward positive X and enter **3D**. The following command starts there from the editor repository root using the local validation build.

```sh
./build/ve016/gpu/editor/VortexEditor --isolated --preview -222,0,0 examples/VE-016/VerticalShowcase.velevel
```

The optional `--isolated` switch leaves workspace preferences untouched. The three preview numbers are world X, world Y and heading in radians. A valid start inside an automatic region selects that region in Inspector. A file path alone opens the plan.

1. Click the scene and walk forward with W. Two pairs of lamps frame a central crystal. Three approach treads rise by six units each. The central platform reaches 24 units. Descend the matching steps toward the gallery.
2. At X = 160 the floor rises to 8 and the ceiling drops from 96 to 64. Turn around inside the gallery to see the red side of the shared wall. Its hall side uses the midnight finish. The grille ahead uses binary transparency and blocks movement.
3. Return to the entrance. Facing east, look left toward the recessed pool at Y = 124. Its floor is −24. Collision stops a direct drop. Place the camera at (−44, 102) in 2D to see the crystal inside it.
4. To the right, inspect the flush compass inset around (−156, −108), then the lowered ceiling at Z = 54 and solid pillars. Follow the bent, subdivided outer wall along negative Y to see the contrasting fragment.
5. Press Escape to release the pointer, then return to 2D. Shift-click the platform, reenter 3D and drag Floor Height. The crystal follows the floor. Undo the change. Alt-click an edge in 2D to inspect the opening, change a lower finish or restore inheritance.

This original fixture has 16 regions, 64 shared vertices, 69 atomic edges, eight sprite instances, eleven materials and two sprite images. The procedural artwork was created for this sample and uses no commercial game data. Use Save As for experiments that should survive a restart.
