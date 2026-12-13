#pragma once

struct Workspace {
    int zoomPercent = 0; // Auto
    bool resources = true;
    bool viewport = true;
    bool inspector = true;
    bool resetLayout = true;
};

void loadWorkspace(Workspace& workspace);
bool drawWorkspace(Workspace& workspace);
