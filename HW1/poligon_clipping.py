import matplotlib.pyplot as plt


class PolygonClippingApp:
    def __init__(self):
        self.fig, self.ax = plt.subplots()
        self.ax.set_title("Weiler–Atherton Polygon Clipping\n"
                          "Left click: add vertex | Right click: close polygon | "
                          "Enter: switch mode | Space: clip")
        self.main_polygons = []  # 主体多边形
        self.clip_polygons = []  # 裁剪多边形
        self.current_points = []  # 当前正在输入的点
        self.is_main = True  # True=输入主体，False=输入裁剪
        self.result_polygons = []  # 裁剪结果多边形

        self.cid_click = self.fig.canvas.mpl_connect('button_press_event', self.on_click)
        self.cid_key = self.fig.canvas.mpl_connect('key_press_event', self.on_key)

        plt.xlim(0, 10)
        plt.ylim(0, 10)
        plt.grid(True)
        plt.show()

    def on_click(self, event):
        if not event.inaxes:
            return

        if event.button == 1:  # 左键添加顶点
            self.current_points.append((event.xdata, event.ydata))
            self.draw_points()
        elif event.button == 3 and len(self.current_points) >= 3:  # 右键闭合
            new_ring = list(self.current_points)
            if self.is_main:
                color = 'blue'
                attached = False
                for pobj in reversed(self.main_polygons):
                    if self._point_in_polygon(new_ring[0], pobj["outer"]) and not any(self._point_in_polygon(new_ring[0], h) for h in pobj["holes"]):
                        pobj["holes"].append(self._ensure_cw(new_ring))
                        self.draw_polygon(new_ring, color=color)
                        attached = True
                        break
                if not attached:
                    self.main_polygons.append({"outer": self._ensure_ccw(new_ring), "holes": []})
                    self.draw_polygon(new_ring, color=color, label='Subject Polygon')
            else:
                color = 'red'
                attached = False
                for pobj in reversed(self.clip_polygons):
                    if self._point_in_polygon(new_ring[0], pobj["outer"]) and not any(self._point_in_polygon(new_ring[0], h) for h in pobj["holes"]):
                        pobj["holes"].append(self._ensure_cw(new_ring))
                        self.draw_polygon(new_ring, color=color)
                        attached = True
                        break
                if not attached:
                    self.clip_polygons.append({"outer": self._ensure_ccw(new_ring), "holes": []})
                    self.draw_polygon(new_ring, color=color, label='Clip Polygon')
            self.current_points = []
            self.ax.figure.canvas.draw()

    def on_key(self, event):
        if event.key == ' ' and self.main_polygons and self.clip_polygons:
            self.perform_clipping()
        elif event.key == 'enter':
            self.is_main = not self.is_main
            mode = "Subject Polygon" if self.is_main else "Clip Polygon"
            print(f"Switched input mode: {mode}")
            self.ax.set_title(f"Weiler–Atherton Polygon Clipping\nCurrent mode: {mode} (Left click to add, Right click to close)")
            self.ax.figure.canvas.draw()

    def draw_points(self):
        xs, ys = zip(*self.current_points)
        self.ax.plot(xs, ys, 'go--')
        self.ax.figure.canvas.draw()

    def draw_polygon(self, points, color, label=None):
        ring = points if points[-1] == points[0] else (points + [points[0]])
        xs, ys = zip(*ring)
        self.ax.plot(xs, ys, color=color, linewidth=2)
        if label:
            self.ax.text(points[0][0], points[0][1], label, color=color, fontsize=10)

    # 几何工具
    @staticmethod
    def _almost_equal(a, b, eps=1e-9):
        return abs(a - b) <= eps

    @staticmethod
    def _orientation(ax, ay, bx, by, cx, cy):
        return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)

    @staticmethod
    def _on_segment(ax, ay, bx, by, px, py):
        if min(ax, bx) - 1e-9 <= px <= max(ax, bx) + 1e-9 and min(ay, by) - 1e-9 <= py <= max(ay, by) + 1e-9:
            return PolygonClippingApp._almost_equal(PolygonClippingApp._orientation(ax, ay, bx, by, px, py), 0.0)
        return False

    @staticmethod
    def _segment_intersection(a1, a2, b1, b2):
        x1, y1 = a1
        x2, y2 = a2
        x3, y3 = b1
        x4, y4 = b2
        dx1, dy1 = x2 - x1, y2 - y1
        dx2, dy2 = x4 - x3, y4 - y3
        denom = dx1 * dy2 - dy1 * dx2
        if PolygonClippingApp._almost_equal(denom, 0.0):
            return (False, None, None, None, None)
        s = ((x3 - x1) * dy2 - (y3 - y1) * dx2) / denom
        t = ((x3 - x1) * dy1 - (y3 - y1) * dx1) / denom
        if -1e-9 <= s <= 1 + 1e-9 and -1e-9 <= t <= 1 + 1e-9:
            ix = x1 + s * dx1
            iy = y1 + s * dy1
            return (True, ix, iy, s, t)
        return (False, None, None, None, None)

    @staticmethod
    def _point_in_polygon(point, polygon):
        x, y = point
        inside = False
        n = len(polygon)
        for i in range(n):
            x1, y1 = polygon[i]
            x2, y2 = polygon[(i + 1) % n]
            if PolygonClippingApp._on_segment(x1, y1, x2, y2, x, y):
                return True
            if ((y1 > y) != (y2 > y)):
                xinters = (x2 - x1) * (y - y1) / (y2 - y1 + 1e-18) + x1
                if x < xinters:
                    inside = not inside
        return inside

    @staticmethod
    def _signed_area(poly):
        if not poly:
            return 0.0
        area = 0.0
        n = len(poly)
        for i in range(n):
            x1, y1 = poly[i]
            x2, y2 = poly[(i + 1) % n]
            area += x1 * y2 - x2 * y1
        return area / 2.0

    @staticmethod
    def _ensure_ccw(poly):
        if PolygonClippingApp._signed_area(poly) < 0:
            return list(reversed(poly))
        return list(poly)

    @staticmethod
    def _ensure_cw(poly):
        if PolygonClippingApp._signed_area(poly) > 0:
            return list(reversed(poly))
        return list(poly)

    @staticmethod
    def _point_in_polygon_with_holes(point, outer, holes):
        if not PolygonClippingApp._point_in_polygon(point, outer):
            return False
        for h in holes:
            if PolygonClippingApp._point_in_polygon(point, h):
                return False
        return True

    # Weiler–Atherton 交集
    def weiler_atherton_intersection(self, subject, clip):
        if not subject or not clip:
            return []

        class Node:
            __slots__ = ("x", "y", "alpha", "inter", "entry", "neigh", "visited")
            def __init__(self, x, y, inter=False, alpha=None):
                self.x = x
                self.y = y
                self.alpha = alpha
                self.inter = inter
                self.entry = None
                self.neigh = None
                self.visited = False

        def build_nodes(poly):
            return [Node(px, py) for px, py in poly]

        subj_nodes = build_nodes(subject)
        clip_nodes = build_nodes(clip)

        intersections = []
        for si in range(len(subj_nodes)):
            sA = subj_nodes[si]
            sB = subj_nodes[(si + 1) % len(subj_nodes)]
            a1 = (sA.x, sA.y)
            a2 = (sB.x, sB.y)
            for ci in range(len(clip_nodes)):
                cA = clip_nodes[ci]
                cB = clip_nodes[(ci + 1) % len(clip_nodes)]
                b1 = (cA.x, cA.y)
                b2 = (cB.x, cB.y)
                ok, ix, iy, ta, tb = self._segment_intersection(a1, a2, b1, b2)
                if ok:
                    intersections.append((si, ta, ci, tb, ix, iy))

        if not intersections:
            if self._point_in_polygon(subject[0], clip):
                return [subject + [subject[0]]]
            if self._point_in_polygon(clip[0], subject):
                return [clip + [clip[0]]]
            return []

        subj_inserts = {}
        clip_inserts = {}
        for si, ta, ci, tb, ix, iy in intersections:
            subj_inserts.setdefault(si, []).append((ta, ix, iy, ci, tb))
            clip_inserts.setdefault(ci, []).append((tb, ix, iy, si, ta))

        def insert_nodes(nodes, inserts_by_edge):
            new_nodes = []
            n = len(nodes)
            for i in range(n):
                A = nodes[i]
                new_nodes.append(A)
                if i in inserts_by_edge:
                    for alpha, ix, iy, _, _ in sorted(inserts_by_edge[i], key=lambda t: t[0]):
                        new_nodes.append(Node(ix, iy, inter=True, alpha=alpha))
            return new_nodes

        subj_nodes = insert_nodes(subj_nodes, subj_inserts)
        clip_nodes = insert_nodes(clip_nodes, clip_inserts)

        for a in [n for n in subj_nodes if n.inter]:
            for b in [n for n in clip_nodes if n.inter]:
                if abs(a.x - b.x) <= 1e-8 and abs(a.y - b.y) <= 1e-8:
                    a.neigh = b
                    b.neigh = a

        subj_inter_indices = [i for i, n in enumerate(subj_nodes) if n.inter]
        if not subj_inter_indices:
            return []

        base_clip = [(c.x, c.y) for c in clip_nodes if not c.inter]
        eps = 1e-7
        for i in subj_inter_indices:
            curr = subj_nodes[i]
            prev = subj_nodes[(i - 1) % len(subj_nodes)]
            vx = curr.x - prev.x
            vy = curr.y - prev.y
            mag = (vx * vx + vy * vy) ** 0.5 or 1.0
            px = curr.x - (vx / mag) * eps
            py = curr.y - (vy / mag) * eps
            inside_before = self._point_in_polygon((px, py), base_clip)
            curr.entry = not inside_before

        results = []
        for i in subj_inter_indices:
            start = subj_nodes[i]
            if start.visited or not start.entry:
                continue
            ring = []
            node = start
            in_subject = True
            while True:
                if node.visited and node is start:
                    break
                node.visited = True
                ring.append((node.x, node.y))
                if node.inter:
                    node = node.neigh
                    in_subject = not in_subject
                current_list = subj_nodes if in_subject else clip_nodes
                idx = current_list.index(node)
                node = current_list[(idx + 1) % len(current_list)]
                if node is start:
                    ring.append((node.x, node.y))
                    break
            if len(ring) >= 4:
                results.append(ring)
        return results

    # 结果边恢复原本红蓝色，未参与裁剪的边统一显示绿色
    def perform_clipping(self):
        self.ax.clear()
        self.ax.set_title("Clipping Result")
        plt.xlim(0, 10)
        plt.ylim(0, 10)
        plt.grid(True)

        # 将原多边形边画成绿色
        for pobj in self.main_polygons:
            outer = pobj["outer"]
            ring = outer if outer[-1] == outer[0] else (outer + [outer[0]])
            xs, ys = zip(*ring)
            self.ax.plot(xs, ys, 'g-', linewidth=2)
            for hole in pobj["holes"]:
                hr = hole if hole[-1] == hole[0] else (hole + [hole[0]])
                hx, hy = zip(*hr)
                self.ax.plot(hx, hy, 'g-', linewidth=2)

        for pobj in self.clip_polygons:
            outer = pobj["outer"]
            ring = outer if outer[-1] == outer[0] else (outer + [outer[0]])
            xs, ys = zip(*ring)
            self.ax.plot(xs, ys, 'g-', linewidth=2)
            for hole in pobj["holes"]:
                hr = hole if hole[-1] == hole[0] else (hole + [hole[0]])
                hx, hy = zip(*hr)
                self.ax.plot(hx, hy, 'g-', linewidth=2)

        # 计算裁剪结果
        result_polygons = []
        for subj in self.main_polygons:
            for clip in self.clip_polygons:
                res_rings = self.weiler_atherton_intersection(subj["outer"], clip["outer"])
                for ring in res_rings:
                    if len(ring) < 3:
                        continue
                    p0 = ring[0]
                    if not self._point_in_polygon_with_holes(p0, subj["outer"], subj["holes"]):
                        continue
                    if not self._point_in_polygon_with_holes(p0, clip["outer"], clip["holes"]):
                        continue
                    result_polygons.append(ring)

        # 绘制裁剪结果边，并恢复原色
        def get_edge_color(p1, p2):
            mx, my = (p1[0]+p2[0])/2, (p1[1]+p2[1])/2
            for pobj in self.main_polygons:
                if self._point_in_polygon_with_holes((mx,my), pobj["outer"], pobj["holes"]):
                    return 'b'
            for pobj in self.clip_polygons:
                if self._point_in_polygon_with_holes((mx,my), pobj["outer"], pobj["holes"]):
                    return 'r'
            return 'g'

        for res in result_polygons:
            n = len(res)
            for i in range(n-1):
                c = get_edge_color(res[i], res[i+1])
                self.ax.plot([res[i][0], res[i+1][0]], [res[i][1], res[i+1][1]], color=c, linewidth=3)

        from matplotlib.lines import Line2D
        legend_elements = [
            Line2D([0], [0], color='blue', lw=2, label='Subject Polygon'),
            Line2D([0], [0], color='red', lw=2, label='Clip Polygon'),
            Line2D([0], [0], color='green', lw=3, label='Result Polygon')
        ]
        self.ax.legend(handles=legend_elements)
        self.ax.figure.canvas.draw()


if __name__ == '__main__':
    PolygonClippingApp()
