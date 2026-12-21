#pragma once

enum class Edge { None, Left, Right, Top, Bottom };

class EdgeLatch {
public:
    // Coordinates are relative to the virtual desktop's top-left, in logical pixels.
    Edge update(double x, double y, int width, int height)
    {
        if (width < 2 || height < 2 || x < 0 || y < 0 || x >= width || y >= height)
            return Edge::None;

        Edge edge = Edge::None;
        if (x < 1)
            edge = Edge::Left;
        else if (x >= width - 1)
            edge = Edge::Right;
        else if (y < 1)
            edge = Edge::Top;
        else if (y >= height - 1)
            edge = Edge::Bottom;
        const bool held = m_onEdge;
        m_onEdge = edge != Edge::None;
        if (held)
            return Edge::None;
        return edge;
    }

private:
    bool m_onEdge = false;
};
