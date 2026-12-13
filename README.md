<div align="center">

<img src="https://raw.githubusercontent.com/xXNukem/Vortex-Engine/main/docs/images/vortex-engine-logo.png" alt="Vortex Editor" width="360">

# Vortex Editor

**Official editing and content creation tools for games powered by Vortex Engine.**

</div>

---

## Overview

Vortex Editor is a native toolset built to work alongside [Vortex Engine](https://github.com/xXNukem/Vortex-Engine).

Its purpose is twofold:

- **Edit and extend content for existing Vortex-based games**, including reconstructed classic FPS titles.
- **Create entirely new games and projects** using Vortex as the technological foundation.

Vortex Editor is not tied to a single game. It is intended to become the main authoring environment for the wider Vortex ecosystem, covering level design, resource organization, in-engine preview and, over time, broader game creation workflows.

## Goals

Vortex Editor is being designed to support:

- creation and editing of levels and playable spaces
- placement and editing of entities, objects and gameplay markers
- material and texture assignment
- project saving and loading
- real-time preview using Vortex Engine
- editing workflows for both existing games and brand-new projects
- future expansion toward full game-development tooling inside the Vortex ecosystem

## Relationship with Vortex Engine

Vortex Editor is a **separate repository and a separate application**.

It consumes Vortex Engine through its public interfaces, but Vortex Engine must remain independent from the editor itself. The editor builds on top of the engine; it does not become part of the engine.

This separation is important for the long-term Vortex ecosystem:

- **Vortex Engine** provides the core technology.
- **Vortex Editor** provides content creation and editing workflows.
- future Vortex tools, such as launchers or auxiliary utilities, can also evolve independently.

## Scope

The editor is intended to support two major use cases:

### 1. Editing existing Vortex-based games

Vortex Editor should allow developers to inspect, modify and expand projects built on Vortex, including classic FPS reconstructions and remasters.

This includes workflows such as:

- adjusting level layout
- moving objects and entities
- changing materials and visual composition
- testing the result directly through Vortex-powered preview

### 2. Creating new games

Vortex Editor should also make it possible to build completely new FPS projects on top of Vortex.

The long-term goal is for Vortex to become not just a reusable engine, but a full ecosystem where developers can create original games with dedicated first-party tools.

## Initial direction

The first milestone is focused on establishing the foundations for a minimal but real editing workflow:

1. define an editable scene/project model
2. create and modify basic level geometry
3. assign wall, floor and ceiling materials
4. place the player start position
5. save and reopen projects
6. preview and navigate the level using Vortex Engine

## Long-term vision

Vortex Editor is envisioned as a central part of the future Vortex ecosystem.

Over time, it may grow beyond basic level editing into a broader creation suite for first-person games, while still respecting the modular architecture and independence of Vortex Engine.

The aim is to provide a practical, native environment for both:

- preserving and extending classic-style games reconstructed with Vortex
- building new games from scratch with the same technology base

## Status

Early planning stage.

The repository currently defines the direction and scope of the tool. Implementation work will begin incrementally, starting from the scene/project foundation.

## License

Planned: MIT License.
